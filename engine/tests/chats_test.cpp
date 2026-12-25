// Saved chats, used the way the app uses them: through the server.

#include "core/files.h"
#include "core/paths.h"
#include "server/chat_store.h"
#include "server/request.h"
#include "support/server.h"

#include <cctype>
#include <fstream>
#include <future>

namespace homefire::test {
namespace {

namespace fs = std::filesystem;

const json example = {
    {"title", "Paris \u00e9t\u00e9 \U0001F1EB\U0001F1F7"},
    {"messages",
     {{{"role", "system"}, {"content", "Be brief."}},
      {{"role", "user"}, {"content", "What is the capital of France?\n\nThink \"twice\"."}},
      {{"role", "assistant"},
       {"content", "Paris."},
       {"model", "SmolLM2-135M-Instruct"},
       {"finish_reason", "stop"},
       {"completion_tokens", 3},
       {"first_token_seconds", 0.2935},
       {"tokens_per_second", 87.125},
       {"dropped_messages", 4}}}}};

class Chats : public ServerTest {
 protected:
  json get(const std::string& path) {
    const auto result = running_->client().Get(path);
    EXPECT_EQ(result->status, 200) << result->body;
    return json::parse(result->body);
  }
  json create(const json& content) {
    const auto result = running_->client().Post("/api/chats", content.dump(), json_type);
    EXPECT_EQ(result->status, 201) << result->body;
    return json::parse(result->body);
  }
  json change(const json& chat, const json& changes) {
    const auto result = running_->client().Patch(address(chat), changes.dump(), json_type);
    EXPECT_EQ(result->status, 200) << result->body;
    return json::parse(result->body);
  }
  static std::string address(const json& chat) { return "/api/chats/" + chat["id"].get<std::string>(); }
  static fs::path file_of(const json& chat) {
    return user_data_folder() / "chats" / (chat["id"].get<std::string>() + ".json");
  }
  void restart() {
    running_.reset();
    running_ = std::make_unique<RunningServer>();
  }

  std::unique_ptr<RunningServer> running_ = std::make_unique<RunningServer>();
};

TEST_F(Chats, AreSavedAndOpenedAgain) {
  EXPECT_EQ(get("/api/chats"), json({{"chats", json::array()}, {"unreadable", json::array()}}));
  const double before = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
  const json created = create(example);
  EXPECT_EQ(created["title"], example["title"]);
  EXPECT_NEAR(created["created"], before, 5);
  EXPECT_EQ(created["updated"], created["created"]);
  EXPECT_FALSE(created.contains("messages"));

  EXPECT_EQ(get("/api/chats")["chats"], json::array({created}));
  json whole = created;
  whole["messages"] = example["messages"];
  EXPECT_EQ(get(address(created)), whole);

  EXPECT_EQ(create(json::object())["title"], "New chat");
}

TEST_F(Chats, SurviveARestart) {
  const json chat = create(example);
  const json before = get(address(chat));
  restart();
  EXPECT_EQ(get(address(chat)), before);
  EXPECT_EQ(get("/api/chats")["chats"], json::array({chat}));
}

TEST_F(Chats, LeaveNoOldTemporaryFiles) {
  const json chat = create(example);
  const auto old_one = file_of(chat).string() + ".123.tmp", new_one = file_of(chat).string() + ".456.tmp";
  const auto foreign = (file_of(chat).parent_path() / "holiday photos.tmp").string();
  for (const auto& path : {old_one, new_one, foreign}) std::ofstream(path) << "from a crash";
  for (const auto& path : {old_one, foreign}) fs::last_write_time(path, fs::file_time_type::clock::now() - std::chrono::hours(1));
  restart();
  EXPECT_FALSE(fs::exists(old_one));
  EXPECT_TRUE(fs::exists(new_one)) << "another Homefire may be saving right now";
  EXPECT_TRUE(fs::exists(foreign)) << "Homefire didn't make this one";
  EXPECT_EQ(get("/api/chats")["chats"], json::array({chat}));
}

TEST_F(Chats, ChangeOnlyWhereTheyShould) {
  const json chat = create(example);
  std::this_thread::sleep_for(5ms);
  const json renamed = change(chat, {{"title", "Another title"}});
  EXPECT_EQ(renamed["title"], "Another title");
  EXPECT_EQ(renamed["updated"], chat["updated"]) << "a new name doesn't make a chat newer";
  EXPECT_EQ(get(address(chat))["messages"], example["messages"]);

  json messages = example["messages"];
  messages.push_back({{"role", "user"}, {"content", "Thanks!"}});
  const json continued = change(chat, {{"messages", messages}});
  EXPECT_EQ(continued["title"], "Another title");
  EXPECT_EQ(continued["created"], chat["created"]);
  EXPECT_GT(continued["updated"], chat["updated"]);
  EXPECT_EQ(get(address(chat))["messages"], messages);
}

TEST_F(Chats, AreListedWithTheLatestFirst) {
  std::vector<json> chats;
  for (const char* title : {"one", "two", "three"}) {
    chats.push_back(create({{"title", title}}));
    std::this_thread::sleep_for(5ms);
  }
  const json changed = change(chats[0], {{"messages", json::array()}});
  EXPECT_EQ(get("/api/chats")["chats"], json::array({changed, chats[2], chats[1]}));
}

TEST_F(Chats, CanBeDeleted) {
  const json chat = create(example);
  const json other = create(example);
  auto client = running_->client();
  EXPECT_EQ(client.Delete(address(chat))->status, 204);
  EXPECT_FALSE(fs::exists(file_of(chat)));
  expect_error(client.Get(address(chat)), 404, "not_found");
  expect_error(client.Patch(address(chat), R"({"title": "x"})", json_type), 404, "not_found");
  expect_error(client.Delete(address(chat)), 404, "not_found");
  EXPECT_EQ(get("/api/chats")["chats"], json::array({other}));
}

TEST_F(Chats, RefuseWhatDoesNotBelongThere) {
  const json chat = create(example);
  const json before = get(address(chat));
  const auto message = [](const json& value) { return json{{"messages", json::array({value})}}; };
  const auto answer = [&](const std::string& name, const json& value) {
    return message({{"role", "assistant"}, {"content", "Hi"}, {name, value}});
  };
  const json too_many(1001, {{"role", "user"}, {"content", "Hi"}});
  const std::vector<json> wrong = {
      json::array(), "text", {{"title", ""}}, {{"title", 5}}, {{"title", nullptr}}, {{"title", std::string(201, 'x')}},
      {{"id", "0123456789abcdef"}}, {{"created", 1}}, {{"titel", "x"}}, {{"messages", "Hi"}}, {{"messages", too_many}},
      message("Hi"), message({{"role", "user"}}), message({{"role", "robot"}, {"content", "Hi"}}),
      message({{"role", "user"}, {"content", std::string(100'001, 'x')}}),
      message({{"role", "user"}, {"content", "Hi"}, {"model", "x"}}), answer("other", 1), answer("finish_reason", "tired"),
      answer("completion_tokens", -1), answer("dropped_messages", 1.5), answer("tokens_per_second", "fast"), answer("model", 1),
      {{"title", "good"}, {"messages", "bad"}},
  };
  auto client = running_->client();
  for (const json& body : wrong) {
    SCOPED_TRACE(body.dump().substr(0, 200));
    expect_error(client.Patch(address(chat), body.dump(), json_type), 400, "invalid_request");
    expect_error(client.Post("/api/chats", body.dump(), json_type), 400, "invalid_request");
  }
  expect_error(client.Post("/api/chats", "{}", "text/plain"), 415, "not_json");
  EXPECT_EQ(get(address(chat)), before);
  EXPECT_EQ(get("/api/chats")["chats"].size(), 1u);
}

// An id becomes a part of a file's path, so nothing else may get through.
TEST_F(Chats, CannotLeadToOtherFiles) {
  create(example);
  write_safely(user_data_folder().parent_path() / "secret.json", example.dump());
  auto client = running_->client();
  for (const std::string id : {"..%2F..%2Fsecret", "%2E%2E%2F%2E%2E%2Fsecret", "../../secret", "0123456789abcdeF", "0123456789abcde",
                               "0123456789abcdef0", "0123456789abcdef%00", "0123456789abcdef.json", "%2A", "", " "}) {
    SCOPED_TRACE(id);
    for (const auto& result : {client.Get("/api/chats/" + id), client.Delete("/api/chats/" + id),
                               client.Patch("/api/chats/" + id, R"({"title": "x"})", json_type)}) {
      ASSERT_TRUE(result);
      EXPECT_TRUE(result->status == 404 || result->status == 400) << result->status << result->body;
    }
  }
  EXPECT_EQ(read_file(user_data_folder().parent_path() / "secret.json"), example.dump());

  // The server's own rules for addresses stop most of these. The store has to stop them by itself too.
  const fs::path folder = home_.folder() / "store";
  ChatStore store(folder);
  const std::string id = store.create(json::parse(example.dump()))["id"];
  json secret = store.open(id);
  secret["id"] = "secret";
  write_safely(home_.folder() / "secret.json", secret.dump());
  std::string capitals = id;
  for (char& c : capitals) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  for (const std::string& wrong : {std::string("../secret"), (home_.folder() / "secret").string(), capitals, "../store/" + id}) {
    SCOPED_TRACE(wrong);
    EXPECT_THROW(store.open(wrong), RequestError);
    EXPECT_THROW(store.change(wrong, {{"title", "x"}}), RequestError);
    EXPECT_THROW(store.remove(wrong), RequestError);
  }
  EXPECT_TRUE(fs::exists(home_.folder() / "secret.json"));
  EXPECT_EQ(store.open(id)["title"], example["title"]);
}

TEST_F(Chats, AreFineWhenAnotherOneIsDamaged) {
  const json good = create(example);
  const std::vector<std::string> damages = {"", "nonsense", "{}", "[]", R"({"id": "wrong"})", read_file(file_of(good)).substr(0, 100)};
  std::vector<json> damaged;
  for (const std::string& content : damages) {
    damaged.push_back(create(example));
    std::ofstream(file_of(damaged.back())) << content;
  }
  damaged.push_back(create(example));
  fs::copy_file(file_of(good), file_of(damaged.back()), fs::copy_options::overwrite_existing);  // the wrong id
  std::ofstream(file_of(good).parent_path() / "notes.txt") << "not a chat";

  const json list = get("/api/chats");
  EXPECT_EQ(list["chats"], json::array({good}));
  EXPECT_EQ(list["unreadable"].size(), damaged.size());
  auto client = running_->client();
  for (const json& chat : damaged) {
    expect_error(client.Get(address(chat)), 500, "failed");
    expect_error(client.Patch(address(chat), R"({"title": "x"})", json_type), 500, "failed");
    EXPECT_EQ(client.Delete(address(chat))->status, 204);
  }
  EXPECT_EQ(get("/api/chats"), json({{"chats", json::array({good})}, {"unreadable", json::array()}}));
}

TEST_F(Chats, StayAsTheyWereIfTheDiskIsTheProblem) {
  const json chat = create(example);
  const json before = get(address(chat));
  const fs::path folder = file_of(chat).parent_path();
  fs::permissions(folder, fs::perms::owner_read | fs::perms::owner_exec);
  auto client = running_->client();
  expect_error(client.Patch(address(chat), R"({"title": "x"})", json_type), 500, "failed");
  expect_error(client.Post("/api/chats", "{}", json_type), 500, "failed");
  expect_error(client.Delete(address(chat)), 500, "failed");
  fs::permissions(folder, fs::perms::owner_all);
  EXPECT_EQ(get(address(chat)), before);
}

TEST_F(Chats, CanBeUsedFromSeveralWindows) {
  const json chat = create(example);
  std::vector<std::future<void>> windows;
  for (int window = 0; window < 6; ++window) {
    windows.push_back(std::async(std::launch::async, [&, window] {
      auto client = running_->client();
      for (int i = 0; i < 10; ++i) {
        const std::string text(1000 * static_cast<std::size_t>(window + 1), static_cast<char>('a' + window));
        const json messages = {{"messages", json::array({{{"role", "user"}, {"content", text}}})}};
        EXPECT_EQ(client.Patch(address(chat), messages.dump(), json_type)->status, 200);
        const json now = get(address(chat));
        const auto content = now["messages"][0]["content"].get<std::string>();
        EXPECT_EQ(content, std::string(content.size(), content[0])) << "a mix of two windows";
      }
    }));
  }
  for (auto& window : windows) window.get();
  EXPECT_EQ(get("/api/chats")["chats"].size(), 1u);
  EXPECT_EQ(std::distance(fs::directory_iterator(file_of(chat).parent_path()), {}), 1) << "a temporary file was left behind";
}

}  // namespace
}  // namespace homefire::test
