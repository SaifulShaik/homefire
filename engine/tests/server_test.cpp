#include "model/forward.h"
#include "server/server.h"

#include "core/error.h"
#include "support/server.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <cstddef>
#include <fstream>
#include <functional>
#include <future>
#include <thread>

namespace homefire::test {
namespace {

const std::string chat = "/v1/chat/completions";

json question(const std::string& text = "is 42") {
  return {{"messages", json::array({{{"role", "user"}, {"content", text}}})}, {"temperature", 0}, {"max_tokens", 20}};
}

// A question whose answer only ends if somebody stops it. Works with the endless model.
json endless_question(bool stream) {
  json request = question();
  request["max_tokens"] = 1'000'000;
  request["stream"] = stream;
  return request;
}

// The tiny model, but allowed to go on for a million tokens. At temperature 0 it repeats itself forever.
std::filesystem::path endless_model() {
  const auto folder = temporary_path("endless");
  std::filesystem::copy(tiny, folder);
  json config = read_json(folder / "config.json");
  config["max_position_embeddings"] = 1'000'000;
  std::ofstream(folder / "config.json") << config;
  return folder;
}

std::vector<json> events_of(const std::string& stream) {
  std::vector<json> events;
  std::size_t from = 0;
  while (from < stream.size()) {
    const auto end = stream.find("\n\n", from);
    const std::string event = stream.substr(from, end - from);
    EXPECT_TRUE(event.starts_with("data: ")) << event;
    events.push_back(event == "data: [DONE]" ? json("[DONE]") : json::parse(event.substr(6)));
    from = end + 2;
  }
  return events;
}

class TinyServer : public ServerTest {
 protected:
  void SetUp() override { running_.load(tiny); }

  RunningServer running_;
};

TEST_F(ServerTest, SaysHowTheEngineIsDoing) {
  RunningServer running;
  auto client = running.client();
  const auto health = [&] { return json::parse(client.Get("/health")->body); };
  EXPECT_EQ(health()["status"], "no_model");
  EXPECT_TRUE(health()["model"].is_null());
  EXPECT_EQ(client.Post(chat, question().dump(), json_type)->status, 503);

  running.engine.load("nothing", "/no/such/folder");
  ASSERT_TRUE(within(5s, [&] { return health()["status"] == "failed"; }));
  EXPECT_FALSE(health()["message"].get<std::string>().empty());
  EXPECT_EQ(client.Post(chat, question().dump(), json_type)->status, 503);

  running.load(tiny);
  EXPECT_EQ(health()["status"], "ready");
  EXPECT_EQ(health()["model"], "tiny-grouped-tied");
  EXPECT_FALSE(health().contains("message"));
  EXPECT_EQ(client.Post(chat, question().dump(), json_type)->status, 200);
}

// A model that takes as long to load as the test wants. In the place of its tokenizer there is a pipe. Whoever
// opens a pipe waits for the other side, so `gate` waits for the engine to begin, and the engine waits for the
// gate to close. Then it fails, because nothing useful came through.
class StuckModel {
 public:
  explicit StuckModel(const std::string& name) : folder(temporary_path(name)) {
    std::filesystem::create_directories(folder);
    mkfifo((folder / "tokenizer.json").c_str(), 0600);
  }
  ~StuckModel() { std::filesystem::remove_all(folder); }
  std::ofstream gate() const { return std::ofstream(folder / "tokenizer.json"); }
  // More than a pipe can hold, so this only ends once the engine is reading. If the gate closed before the engine has
  // woken up, macOS would let it wait for the next one, forever.
  static void close(std::ofstream& gate) {
    gate << std::string(1 << 18, ' ');
    gate.close();
  }

  const std::filesystem::path folder;
};

TEST_F(ServerTest, KeepsLoadingIfAnotherModelIsPickedInTheMeantime) {
  RunningServer running;
  const StuckModel first("first"), second("second");
  running.engine.load("first", first.folder);
  std::ofstream first_gate = first.gate();
  running.engine.load("second", second.folder);
  StuckModel::close(first_gate);
  std::ofstream second_gate = second.gate();  // by now, the engine is done with the first one
  EXPECT_EQ(running.engine.status().state, EngineStatus::State::loading) << "the first one's failure doesn't matter any more";
  EXPECT_EQ(running.engine.status().model, "second");
  EXPECT_EQ(running.engine.status().problem, "");
  StuckModel::close(second_gate);
  EXPECT_TRUE(within(5s, [&] { return running.engine.status().state == EngineStatus::State::failed; }));
  EXPECT_FALSE(running.engine.status().problem.empty());
}

TEST_F(ServerTest, APortBelongsToOneServer) {
  Engine engine;
  const Server first(engine, 0);
  EXPECT_THROW(Server(engine, first.port()), Error);
}

sockaddr_in this_computer(int port) {
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(static_cast<std::uint16_t>(port));
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return address;
}

template <typename Address>
bool can_connect(const Address& address) {
  const auto* general = reinterpret_cast<const sockaddr*>(&address);
  const int connection = socket(general->sa_family, SOCK_STREAM, 0);
  // Some addresses don't respond at all, and connecting normally would take minutes to give up. A server on
  // this computer responds at once.
  fcntl(connection, F_SETFL, O_NONBLOCK);
  int problem = connect(connection, general, sizeof(address)) == 0 ? 0 : errno;
  if (problem == EINPROGRESS) {
    pollfd waiting{connection, POLLOUT, 0};
    socklen_t size = sizeof(problem);
    if (poll(&waiting, 1, 300) != 1) problem = ETIMEDOUT;
    else getsockopt(connection, SOL_SOCKET, SO_ERROR, &problem, &size);
  }
  close(connection);
  return problem == 0;
}

// Other computers reach this one through its other addresses. None of them may lead to the server.
TEST_F(ServerTest, CanOnlyBeReachedFromThisComputer) {
  const RunningServer running;
  const auto port = htons(static_cast<std::uint16_t>(running.server.port()));
  EXPECT_TRUE(can_connect(this_computer(running.server.port())));

  ifaddrs* addresses = nullptr;
  ASSERT_EQ(getifaddrs(&addresses), 0);
  for (const ifaddrs* each = addresses; each != nullptr; each = each->ifa_next) {
    if (each->ifa_addr != nullptr && each->ifa_addr->sa_family == AF_INET) {
      auto address = *reinterpret_cast<const sockaddr_in*>(each->ifa_addr);
      address.sin_port = port;
      EXPECT_EQ(can_connect(address), address.sin_addr.s_addr == htonl(INADDR_LOOPBACK)) << each->ifa_name;
    } else if (each->ifa_addr != nullptr && each->ifa_addr->sa_family == AF_INET6) {
      auto address = *reinterpret_cast<const sockaddr_in6*>(each->ifa_addr);
      address.sin6_port = port;
      EXPECT_FALSE(can_connect(address)) << each->ifa_name;
    }
  }
  freeifaddrs(addresses);
}

TEST_F(TinyServer, ListsTheModelInUse) {
  const json models = json::parse(running_.client().Get("/v1/models")->body);
  EXPECT_EQ(models["object"], "list");
  int loaded = 0;
  for (const json& model : models["data"]) {
    if (!model["loaded"]) continue;
    ++loaded;
    EXPECT_EQ(model["id"], "tiny-grouped-tied");
  }
  EXPECT_EQ(loaded, 1);
}

TEST_F(TinyServer, AnswersLikeTheEngineItself) {
  const LoadedModel loaded(tiny);
  const std::vector<ChatMessage> messages = {{"system", "Be brief."}, {"user", "is 42"}, {"assistant", "yes"}, {"user", "is 7"}};
  Generation direct(loaded, chat_prompt(loaded.tokenizer, messages),
                    {.sampling = {.temperature = 0}, .max_tokens = 20, .stop_tokens = end_of_answer(loaded.tokenizer)});
  std::string expected;
  while (direct.finish_reason() == FinishReason::none) expected += direct.step();
  ASSERT_FALSE(expected.empty());

  json request = question();
  request["messages"] = json::array();
  for (const auto& [role, content] : messages) request["messages"].push_back({{"role", role}, {"content", content}});
  const auto result = running_.client().Post(chat, request.dump(), json_type);
  ASSERT_TRUE(result);
  EXPECT_EQ(result->status, 200);
  const json answer = json::parse(result->body);
  EXPECT_EQ(answer["object"], "chat.completion");
  EXPECT_EQ(answer["model"], "tiny-grouped-tied");
  EXPECT_EQ(answer["choices"][0]["message"], json({{"role", "assistant"}, {"content", expected}}));
  EXPECT_EQ(answer["choices"][0]["finish_reason"], "length");
  const auto prompt = direct.statistics().prompt_tokens;
  EXPECT_EQ(answer["usage"], json({{"prompt_tokens", prompt}, {"completion_tokens", 20}, {"total_tokens", prompt + 20},
                                   {"prompt_tokens_details", {{"cached_tokens", 0}}}}));
  EXPECT_GT(answer["timings"]["first_token_seconds"], 0);
  EXPECT_GT(answer["timings"]["tokens_per_second"], 0);

  request["stream"] = true;
  for (const bool include_usage : {false, true}) {
    request["stream_options"] = {{"include_usage", include_usage}};
    const auto streamed = running_.client().Post(chat, request.dump(), json_type);
    ASSERT_TRUE(streamed);
    EXPECT_EQ(streamed->get_header_value("Content-Type"), "text/event-stream");
    std::vector<json> events = events_of(streamed->body);
    ASSERT_GT(events.size(), 4u);
    EXPECT_EQ(events.back(), "[DONE]");
    events.pop_back();
    if (include_usage) {
      json usage = events.back()["usage"];
      EXPECT_GE(usage["prompt_tokens_details"]["cached_tokens"], cache_block) << "the same question was just answered";
      usage["prompt_tokens_details"] = answer["usage"]["prompt_tokens_details"];
      EXPECT_EQ(usage, answer["usage"]);
      EXPECT_TRUE(events.back()["choices"].empty());
      EXPECT_TRUE(events.back().contains("timings"));
      events.pop_back();
    }
    EXPECT_EQ(events.front()["choices"][0]["delta"]["role"], "assistant");
    EXPECT_EQ(events.back()["choices"][0]["finish_reason"], "length");
    std::string text;
    for (const json& event : events) {
      EXPECT_EQ(event["object"], "chat.completion.chunk");
      EXPECT_EQ(event["id"], events.front()["id"]);
      text += event["choices"][0]["delta"].value("content", "");
    }
    EXPECT_EQ(text, expected);
  }
}

TEST_F(TinyServer, SaysHowLikelyEachTokenWas) {
  json request = question();
  request["logprobs"] = true;
  const json answer = json::parse(running_.client().Post(chat, request.dump(), json_type)->body);
  const json tokens = answer["choices"][0]["logprobs"]["content"];
  EXPECT_EQ(tokens.size(), answer["usage"]["completion_tokens"]);

  // The same worked out by hand: the whole text at once, with the shares of the scores after each token.
  const LoadedModel loaded(tiny);
  std::vector<TokenId> text = chat_prompt(loaded.tokenizer, std::vector<ChatMessage>{{"user", request["messages"][0]["content"].get<std::string>()}});
  KeyValueCache cache(loaded.model.config);
  auto rows = forward(loaded.model, text, cache);
  for (const json& token : tokens) {
    std::vector<float> chances = score(loaded.model, rows.row(rows.rows - 1));
    const auto likeliest = std::ranges::max_element(chances) - chances.begin();
    cpu::softmax(chances);
    ASSERT_NEAR(token["logprob"].get<double>(), std::log(chances[static_cast<std::size_t>(likeliest)]), 1e-5);
    const std::vector<TokenId> next = {static_cast<TokenId>(likeliest)};
    std::string bytes;
    for (const int byte : token["bytes"]) bytes += static_cast<char>(byte);
    ASSERT_EQ(bytes, loaded.tokenizer.decode(next));
    rows = forward(loaded.model, next, cache);
  }

  request["stream"] = true;
  json streamed = json::array();
  for (const json& event : events_of(running_.client().Post(chat, request.dump(), json_type)->body)) {
    if (!event.is_object() || !event["choices"][0].contains("logprobs")) continue;
    for (const json& token : event["choices"][0]["logprobs"]["content"]) streamed.push_back(token);
  }
  EXPECT_EQ(streamed, tokens);
}

TEST_F(TinyServer, ShowsWhoOwnsTheCache) {
  auto client = running_.client();
  json map = json::parse(client.Get("/api/cache")->body);
  EXPECT_EQ(map["blocks"], json::array());
  const json answer = json::parse(client.Post(chat, question().dump(), json_type)->body);
  map = json::parse(client.Get("/api/cache")->body);
  // The last token never goes through the model, and only full blocks are kept.
  const std::size_t tokens = answer["usage"]["total_tokens"].get<std::size_t>() - 1;
  ASSERT_EQ(map["blocks"].size(), tokens / cache_block);
  for (std::size_t i = 0; i < map["blocks"].size(); ++i) EXPECT_EQ(map["blocks"][i], json({i, 1, true}));
  EXPECT_EQ(map["total"], running_.engine.status().cache_total);
}

// Sends these bytes and returns everything that comes back until the server closes the connection.
std::string send_raw(int port, const std::string& bytes) {
  const int connection = socket(AF_INET, SOCK_STREAM, 0);
  const sockaddr_in address = this_computer(port);
  EXPECT_EQ(connect(connection, reinterpret_cast<const sockaddr*>(&address), sizeof(address)), 0);
  EXPECT_EQ(send(connection, bytes.data(), bytes.size(), 0), std::ssize(bytes));
  const timeval patience{.tv_sec = 10, .tv_usec = 0};
  setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof(patience));
  std::string answer;
  char buffer[4096];
  while (const auto size = recv(connection, buffer, sizeof(buffer), 0)) {
    if (size < 0) break;
    answer.append(buffer, static_cast<std::size_t>(size));
  }
  close(connection);
  return answer;
}

TEST_F(TinyServer, LeavesOutTheOldestMessagesIfAsked) {
  const json system = {{"role", "system"}, {"content", "Be brief."}};
  const json last = {{"role", "user"}, {"content", "is 42"}};
  json request = question();
  request["messages"] = json::array({system});
  for (int i = 0; i < 12; ++i) {
    request["messages"].push_back({{"role", "user"}, {"content", "is " + std::to_string(i) + " more than " + std::to_string(i + 1)}});
    request["messages"].push_back({{"role", "assistant"}, {"content", "no it is not"}});
  }
  request["messages"].push_back(last);
  auto client = running_.client();
  const auto ask = [&](const json& body) { return client.Post(chat, body.dump(), json_type); };
  expect_error(ask(request), 400, "too_long");
  request["truncation"] = "disabled";
  expect_error(ask(request), 400, "too_long");

  request["truncation"] = "auto";
  const auto result = ask(request);
  ASSERT_EQ(result->status, 200) << result->body;
  const json answer = json::parse(result->body);
  const std::size_t dropped = answer["dropped_messages"];
  EXPECT_GT(dropped, 0u);
  EXPECT_EQ(dropped % 2, 0u) << "an answer goes together with its question";
  // Room for 20 tokens of the answer in a model that can handle 256.
  EXPECT_LE(answer["usage"]["prompt_tokens"], 236);
  EXPECT_EQ(answer["usage"]["completion_tokens"], 20);

  // It is the same answer as without these messages.
  json shorter = question();
  shorter["messages"] = request["messages"];
  shorter["messages"].erase(shorter["messages"].begin() + 1, shorter["messages"].begin() + 1 + static_cast<std::ptrdiff_t>(dropped));
  EXPECT_EQ(shorter["messages"].front(), system);
  EXPECT_EQ(shorter["messages"].back(), last);
  const json same = json::parse(ask(shorter)->body);
  EXPECT_EQ(same["choices"], answer["choices"]);
  EXPECT_EQ(same["usage"]["prompt_tokens"], answer["usage"]["prompt_tokens"]);
  EXPECT_FALSE(same.contains("dropped_messages"));

  // A very high limit for the answer only gets a quarter of the room.
  json greedy = request;
  greedy["max_tokens"] = 1'000'000;
  const json long_answer = json::parse(ask(greedy)->body);
  EXPECT_LE(long_answer["usage"]["prompt_tokens"], 192);
  EXPECT_GT(long_answer["usage"]["prompt_tokens"], 128);

  request["stream"] = true;
  const std::vector<json> events = events_of(ask(request)->body);
  EXPECT_EQ(events.front()["dropped_messages"], dropped);
  EXPECT_FALSE(events[1].contains("dropped_messages"));

  // Nothing helps if the question alone is too long.
  json too_long = question(std::string(5000, 'a'));
  too_long["truncation"] = "auto";
  expect_error(ask(too_long), 400, "too_long");
}

// The app's files are sent as they are, and nothing outside their folder is.
TEST_F(ServerTest, SendsTheApp) {
  const auto outside = temporary_path("app"), folder = outside / "dist";
  std::filesystem::create_directories(folder / "assets");
  std::ofstream(outside / "secret.txt") << "secret";
  std::ofstream(folder / "index.html") << "<!doctype html>the app";
  std::ofstream(folder / "assets/app.js") << "start()";
  std::ofstream(folder / "assets/app.css") << "body {}";
  std::filesystem::create_symlink(outside / "secret.txt", folder / "way-out.txt");
  Engine engine;
  Server server(engine, 0, {}, folder);
  std::thread serving([&] { server.run(); });
  httplib::Client client("127.0.0.1", server.port());

  for (const auto& [path, type, content] : std::vector<std::array<std::string, 3>>{
           {"/", "text/html", "<!doctype html>the app"},
           {"/assets/app.js", "text/javascript", "start()"},
           {"/assets/app.css", "text/css", "body {}"}}) {
    SCOPED_TRACE(path);
    const auto result = client.Get(path);
    EXPECT_EQ(result->status, 200);
    EXPECT_TRUE(result->get_header_value("Content-Type").starts_with(type)) << result->get_header_value("Content-Type");
    EXPECT_EQ(result->body, content);
    EXPECT_EQ(result->get_header_value("X-Content-Type-Options"), "nosniff");
    const std::string rules = result->get_header_value("Content-Security-Policy");
    EXPECT_NE(rules.find("default-src 'none'"), std::string::npos) << rules;
    EXPECT_NE(rules.find("frame-ancestors 'none'"), std::string::npos) << rules;
    EXPECT_EQ(rules.find("unsafe"), std::string::npos) << rules;
    expect_error(client.Get(path, httplib::Headers{{"Sec-Fetch-Site", "cross-site"}}), 403, "not_allowed");
    expect_error(client.Get(path, httplib::Headers{{"Host", "evil.example"}}), 403, "not_allowed");
  }
  EXPECT_EQ(client.Get("/health")->status, 200) << "the API is still there";
  expect_error(client.Get("/nothing.js"), 404, "not_found");
  for (const std::string path : {"/../secret.txt", "/%2e%2e/secret.txt", "/assets/../../secret.txt", "/assets/..%2f..%2fsecret.txt",
                                 "//secret.txt", "/..\\secret.txt", "/way-out.txt"}) {
    const std::string answer = send_raw(server.port(), std::format("GET {} HTTP/1.1\r\nHost: 127.0.0.1:{}\r\nConnection: close\r\n\r\n", path, server.port()));
    EXPECT_TRUE(answer.starts_with("HTTP/1.1 4")) << path << "\n" << answer;
    EXPECT_EQ(answer.find("\r\n\r\nsecret"), std::string::npos) << path;
  }
  engine.stop();
  server.stop();
  serving.join();
  std::filesystem::remove_all(outside);
}

TEST_F(ServerTest, SaysIfTheAppIsNotBuilt) {
  Engine engine;
  EXPECT_THROW(Server(engine, 0, {}, "/no/such/folder"), Error);
  const RunningServer running;
  const auto result = running.client().Get("/");
  expect_error(result, 404, "not_found");
  EXPECT_NE(result->body.find("isn't built"), std::string::npos) << result->body;
}

TEST_F(TinyServer, UsesTheSettingsOfTheRequest) {
  const auto answer_to = [&](const json& changes) {
    json request = question();
    request.update(changes);
    const auto result = running_.client().Post(chat, request.dump(), json_type);
    EXPECT_EQ(result->status, 200) << result->body;
    return json::parse(result->body)["choices"][0]["message"]["content"].get<std::string>();
  };
  const std::string usual = answer_to(json::object());
  const std::size_t letter = usual.find_first_of("abcdefghijklmnopqrstuvwxyz", usual.size() / 2);
  ASSERT_NE(letter, std::string::npos);
  const std::string stop(1, usual[letter]);
  EXPECT_EQ(answer_to({{"stop", stop}}), usual.substr(0, usual.find(stop)));
  EXPECT_EQ(answer_to({{"stop", {"never comes", stop}}}), usual.substr(0, usual.find(stop)));
  EXPECT_EQ(answer_to({{"max_tokens", nullptr}, {"max_completion_tokens", 20}}), usual);
  EXPECT_EQ(answer_to({{"model", "tiny-grouped-tied"}, {"n", 1}, {"logprobs", false}, {"top_logprobs", 0}, {"top_k", 5}, {"top_p", 1}}), usual);
  const json hot = {{"temperature", 1}, {"seed", 7}};
  EXPECT_EQ(answer_to(hot), answer_to(hot));
  EXPECT_NE(answer_to(hot), answer_to({{"temperature", 1}, {"seed", 8}}));
  EXPECT_NE(answer_to({{"temperature", 1}}), answer_to({{"temperature", 1}})) << "without a seed, every answer is different";
}

TEST_F(TinyServer, RefusesOtherWebsites) {
  const std::string port = std::to_string(running_.server.port());
  const std::vector<std::pair<httplib::Headers, bool>> cases = {
      {{}, true},
      {{{"Host", "localhost:" + port}}, true},
      {{{"Origin", "http://127.0.0.1:" + port}}, true},
      {{{"Origin", "http://localhost:" + port}, {"Sec-Fetch-Site", "same-origin"}}, true},
      {{{"Sec-Fetch-Site", "none"}}, true},
      {{{"Host", "evil.example:" + port}}, false},
      {{{"Host", "127.0.0.1"}}, false},
      {{{"Host", "127.0.0.1:1"}}, false},
      {{{"Host", "127.0.0.1:" + port + ".evil.example"}}, false},
      {{{"Origin", "http://evil.example"}}, false},
      {{{"Origin", "https://127.0.0.1:" + port}}, false},
      {{{"Origin", "http://127.0.0.1:5173"}}, false},
      {{{"Origin", "http://127.0.0.1:" + port + ".evil.example"}}, false},
      {{{"Origin", "null"}}, false},
      {{{"Origin", "http://127.0.0.1:" + port}, {"Origin", "http://evil.example"}}, false},
      {{{"Sec-Fetch-Site", "cross-site"}}, false},
      {{{"Sec-Fetch-Site", "same-site"}}, false},
  };
  for (const auto& [headers, allowed] : cases) {
    SCOPED_TRACE(headers.empty() ? "no headers" : headers.begin()->first + ": " + headers.begin()->second);
    auto client = running_.client();
    for (const auto& result : {client.Get("/health", headers), client.Post(chat, headers, question().dump(), json_type)}) {
      if (allowed) {
        EXPECT_EQ(result->status, 200) << result->body;
      } else {
        expect_error(result, 403, "not_allowed");
      }
      EXPECT_FALSE(result->has_header("Access-Control-Allow-Origin"));
    }
  }
  EXPECT_EQ(running_.client().Options(chat, {{"Origin", "http://evil.example"}})->status, 403);
  EXPECT_TRUE(send_raw(running_.server.port(), "GET /health HTTP/1.0\r\n\r\n").starts_with("HTTP/1.1 403"));
  const std::string two_hosts = std::format("GET /health HTTP/1.1\r\nHost: 127.0.0.1:{}\r\nHost: evil.example\r\nConnection: close\r\n\r\n", port);
  EXPECT_TRUE(send_raw(running_.server.port(), two_hosts).starts_with("HTTP/1.1 4"));
}

// A website decides what is in the body of its request. If the server took that for a second request, the
// website could write any Host and Origin it likes. The library closes the connection after every error.
TEST_F(TinyServer, DoesNotTakeTheRestOfARefusedRequestForANewOne) {
  const int port = running_.server.port();
  const std::string hidden = std::format("GET /health HTTP/1.1\r\nHost: 127.0.0.1:{}\r\n\r\n", port);
  const std::string answer = send_raw(port, std::format("POST /v1/chat/completions HTTP/1.1\r\nHost: 127.0.0.1:{}\r\nOrigin: http://evil.example\r\n"
                                                        "Content-Type: text/plain\r\nContent-Length: {}\r\n\r\n{}", port, hidden.size(), hidden));
  EXPECT_TRUE(answer.starts_with("HTTP/1.1 403")) << answer;
  EXPECT_EQ(answer.find("HTTP/1.1", 8), std::string::npos) << answer;
}

TEST_F(TinyServer, RefusesMalformedRequests) {
  const auto with = [](const std::string& name, const json& value) {
    json request = question();
    request[name] = value;
    return request.dump();
  };
  const auto message = [&](const json& value) { return with("messages", json::array({value})); };
  const std::vector<std::string> bodies = {
      "", "nonsense", "{", "[]", "42", "null", "{}", "{\"messages\": [}", "\xFF\xFE", std::string(100'000, '['),
      std::string(400'000, '[') + std::string(400'000, ']'),
      "{\"stop\": " + std::string(400'000, '[') + std::string(400'000, ']') + "}",
      "{\"new\": " + std::string(400'000, '[') + std::string(400'000, ']') + "}",
      "{\"messages\": [{\"role\": \"user\", \"content\": \"\xFF\"}]}",
      with("messages", json::array()), with("messages", "Hi"), with("messages", nullptr), message("Hi"), message(json::object()),
      message({{"role", "user"}}), message({{"content", "Hi"}}), message({{"role", "robot"}, {"content", "Hi"}}),
      message({{"role", "user"}, {"content", 1}}), message({{"role", "user"}, {"content", nullptr}}),
      message({{"role", "user"}, {"content", "Hi"}, {"extra", 1}}),
      with("temperature", "hot"), with("temperature", -1), with("temperature", 2.5), with("top_p", 1.5), with("top_p", true),
      with("top_k", -1), with("top_k", 1.5), with("seed", -1), with("seed", "x"), with("max_tokens", 0), with("max_tokens", -5),
      with("max_tokens", 1e300), with("stop", ""), with("stop", 5), with("stop", {"a", "b", "c", "d", "e"}), with("stop", {1}),
      with("truncation", "always"), with("truncation", true),
      with("stream", "yes"), with("stream_options", true), with("stream_options", {{"other", true}}), with("model", 7),
      with("n", 2), with("tools", json::array()), with("temprature", 1), with(std::string(1000, 'x'), 1),
  };
  auto client = running_.client();
  for (const std::string& body : bodies) {
    SCOPED_TRACE(body.substr(0, 200));
    expect_error(client.Post(chat, body, json_type), 400, "invalid_request");
  }
  expect_error(client.Post(chat, question().dump(), "text/plain"), 415, "not_json");
  expect_error(client.Post(chat, with("model", "another"), json_type), 404, "model_not_loaded");
  expect_error(client.Get("/nothing"), 404, "not_found");
  expect_error(client.Get("/%FF%00"), 404, "not_found");
  expect_error(client.Post("/health", "{}", json_type), 404, "not_found");
  EXPECT_TRUE(send_raw(running_.server.port(), "nonsense\r\n\r\n").starts_with("HTTP/1.1 400"));
  EXPECT_EQ(client.Post(chat, question().dump(), json_type)->status, 200) << "still works after all of that";
}

TEST_F(TinyServer, RefusesTooMuch) {
  auto client = running_.client();
  json request = question(std::string(100'000, 'a'));
  expect_error(client.Post(chat, request.dump(), json_type), 400, "too_long");
  expect_error(client.Post(chat, question(std::string(100'001, 'a')).dump(), json_type), 400, "invalid_request");
  request = question("a");
  while (request["messages"].size() < 1000) request["messages"].push_back(request["messages"][0]);
  expect_error(client.Post(chat, request.dump(), json_type), 400, "too_long");
  request["messages"].push_back(request["messages"][0]);
  expect_error(client.Post(chat, request.dump(), json_type), 400, "invalid_request");
  expect_error(client.Post(chat, std::string(1'000'001, ' '), json_type), 413, "too_large");
  // The same, but without saying the size beforehand.
  const std::string spaces(10'000, ' ');
  const auto endless = [&](std::size_t, httplib::DataSink& sink) { return sink.write(spaces.data(), spaces.size()); };
  const auto result = client.Post(chat, endless, json_type);
  if (result) expect_error(result, 413, "too_large");
  EXPECT_EQ(running_.client().Post(chat, question().dump(), json_type)->status, 200);
}

TEST_F(TinyServer, AnswersManyClients) {
  std::vector<std::future<std::string>> answers;
  const auto ask = [&](int number) {
    const auto result = running_.client().Post(chat, question("is " + std::to_string(number)).dump(), json_type);
    return result ? json::parse(result->body)["choices"][0]["message"]["content"].get<std::string>() : to_string(result.error());
  };
  for (int i = 0; i < 16; ++i) answers.push_back(std::async(std::launch::async, ask, i));
  for (int i = 0; i < 16; ++i) EXPECT_EQ(answers[static_cast<std::size_t>(i)].get(), ask(i)) << i;
}

class EndlessServer : public ServerTest {
 protected:
  void SetUp() override { running_.load(folder_); }
  // Stopping the server ends all answers, also if the test failed somewhere in the middle.
  void TearDown() override {
    running_.stop();
    std::filesystem::remove_all(folder_);
  }

  // Lets somebody ask on a thread of their own. They are called when the first words arrive.
  void ask_in_background(const json& request, const std::function<void()>& begun = [] {}) {
    readers_.push_back(std::async(std::launch::async, [this, request, begun] {
      std::string received;
      auto client = running_.client();
      client.Post(chat, httplib::Headers{}, request.dump(), json_type, [&](const char* data, std::size_t size) {
        if (received.empty()) begun();
        received.append(data, size);
        return true;
      });
      return received;
    }));
  }
  // Returns once the first words have arrived.
  void start_endless_answer() {
    const auto begun = std::make_shared<std::promise<void>>();
    ask_in_background(endless_question(true), [begun] { begun->set_value(); });
    ASSERT_EQ(begun->get_future().wait_for(10s), std::future_status::ready);
  }

  bool has(std::size_t running, std::size_t waiting) {
    return within(5s, [&] {
      const EngineStatus status = running_.engine.status();
      return status.running == running && status.waiting == waiting;
    });
  }
  std::shared_ptr<Answer> ask_engine(GenerationOptions options = {}) {
    return running_.engine.ask(folder_.filename().string(), {{"user", "is 42"}}, std::move(options));
  }

  const std::filesystem::path folder_ = endless_model();
  std::vector<std::future<std::string>> readers_;
  // One answer at a time, so that the second one has to wait.
  RunningServer running_{DownloadOptions{}, EngineLimits{.running = 1}};
};

TEST_F(EndlessServer, StopsWhenTheReaderOfAStreamLeaves) {
  int pieces = 0;
  auto client = running_.client();
  client.Post(chat, httplib::Headers{}, endless_question(true).dump(), json_type, [&](const char*, std::size_t) { return ++pieces < 5; });
  EXPECT_EQ(pieces, 5);
  EXPECT_TRUE(has(0, 0));
}

TEST_F(EndlessServer, StopsWhenSomebodyWaitingForTheWholeAnswerLeaves) {
  auto client = running_.client();
  client.set_read_timeout(300ms);
  auto gave_up = std::async(std::launch::async, [&] { return !client.Post(chat, endless_question(false).dump(), json_type); });
  EXPECT_TRUE(has(1, 0));
  EXPECT_TRUE(gave_up.get());
  EXPECT_TRUE(has(0, 0));
}

TEST_F(EndlessServer, KeepsNoPlaceForSomebodyWhoLeft) {
  start_endless_answer();
  auto client = running_.client();
  client.set_read_timeout(300ms);
  auto gave_up = std::async(std::launch::async, [&] { return !client.Post(chat, question().dump(), json_type); });
  EXPECT_TRUE(has(1, 1));
  EXPECT_TRUE(gave_up.get());
  EXPECT_TRUE(has(1, 0)) << "the first answer goes on";
}

TEST_F(EndlessServer, StillRespondsWhenTheLineIsFull) {
  start_endless_answer();
  for (std::size_t i = 0; i < Engine::most_waiting; ++i) ask_in_background(question());
  EXPECT_TRUE(has(1, Engine::most_waiting));

  auto client = running_.client();
  client.set_read_timeout(5s);
  const auto health = client.Get("/health");
  ASSERT_TRUE(health) << to_string(health.error());
  EXPECT_EQ(health->status, 200);
  const auto refused = client.Post(chat, question().dump(), json_type);
  ASSERT_TRUE(refused) << to_string(refused.error());
  expect_error(refused, 429, "busy");
  EXPECT_EQ(refused->get_header_value("Retry-After"), "1");
}

TEST_F(EndlessServer, TellsEverybodyWhenItShutsDown) {
  start_endless_answer();
  ask_in_background(question());
  EXPECT_TRUE(has(1, 1));
  running_.stop();
  EXPECT_EQ(events_of(readers_[0].get()).back()["error"]["code"], "failed");
  const json error = json::parse(readers_[1].get())["error"];
  EXPECT_EQ(error["code"], "failed");
  EXPECT_EQ(error["type"], "server_error");
  const auto update = ask_engine()->next(0ms);
  ASSERT_TRUE(update);
  EXPECT_EQ(update->kind, Answer::Update::Kind::failed);
}

TEST_F(EndlessServer, CountsTheTimeInTheLine) {
  const auto first = ask_engine({.sampling = {.temperature = 0}, .max_tokens = 1'000'000});
  const auto second = ask_engine({.max_tokens = 1});
  std::this_thread::sleep_for(200ms);
  running_.engine.cancel(*first);
  std::optional<Answer::Update> update;
  do update = second->next(5s);
  while (update && update->kind != Answer::Update::Kind::finished);
  ASSERT_TRUE(update);
  EXPECT_GE(update->statistics.seconds_to_first_token, 0.2);
  EXPECT_LT(update->statistics.seconds_to_first_token, 5);
  const std::vector<Step> steps = running_.engine.steps().since(0);
  EXPECT_EQ(steps.back().first_token_seconds, std::vector{update->statistics.seconds_to_first_token});
}

TEST_F(EndlessServer, SwitchesModels) {
  Engine& engine = running_.engine;
  const auto is = [&](EngineStatus::State state, const std::string& model) {
    return engine.status().state == state && engine.status().model == model;
  };
  const auto endless = ask_engine({.sampling = {.temperature = 0}, .max_tokens = 1'000'000});
  EXPECT_TRUE(has(1, 0));
  // The status changes at once, although an answer is still being written.
  engine.load("first", tiny);
  EXPECT_TRUE(is(EngineStatus::State::loading, "first"));
  engine.load("second", HOMEFIRE_TEST_DATA "/tiny-full-untied");
  EXPECT_TRUE(is(EngineStatus::State::loading, "second"));
  engine.cancel(*endless);
  EXPECT_TRUE(within(5s, [&] { return is(EngineStatus::State::ready, "second"); }));

  const auto answer = engine.ask("second", {{"user", "is 42"}}, {.max_tokens = 1});
  EXPECT_EQ(answer->next(5s)->kind, Answer::Update::Kind::started);
  engine.unload();
  EXPECT_TRUE(is(EngineStatus::State::no_model, ""));
  EXPECT_EQ(engine.ask("second", {{"user", "is 42"}}, {})->next(5s)->kind, Answer::Update::Kind::failed);
  EXPECT_TRUE(is(EngineStatus::State::no_model, ""));
}

TEST_F(EndlessServer, DoesNotAnswerWithAnotherModel) {
  const auto first = ask_engine({.sampling = {.temperature = 0}, .max_tokens = 1'000'000});
  const auto second = ask_engine();
  EXPECT_TRUE(has(1, 1));
  running_.engine.load("tiny-grouped-tied", tiny);
  EXPECT_FALSE(second->next(50ms)) << "the answer that is being written goes on";
  running_.engine.cancel(*first);
  const auto update = second->next(5s);
  ASSERT_TRUE(update);
  EXPECT_EQ(update->kind, Answer::Update::Kind::failed);
  EXPECT_EQ(running_.engine.status().model, "tiny-grouped-tied");
}

}  // namespace
}  // namespace homefire::test
