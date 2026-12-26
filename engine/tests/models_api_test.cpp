// Downloading, loading and deleting models through the server.

#include "core/memory.h"
#include "core/paths.h"
#include "support/server.h"

#include <fstream>

namespace homefire::test {
namespace {

namespace fs = std::filesystem;

const std::string small = "SmolLM2-135M-Instruct";
const std::string medium = "SmolLM2-360M-Instruct";

// Stands in for Hugging Face. It has what is in `folder`, or nothing.
class Hub {
 public:
  explicit Hub(const fs::path& folder = {}) {
    server_.Get(".*/([^/]+)", [this, folder](const httplib::Request& request, httplib::Response& response) {
      if (stuck_) {
        response.set_content_provider(1000, "application/octet-stream", [this](std::size_t offset, std::size_t, httplib::DataSink& sink) {
          if (offset < 400) return sink.write(std::string(400, 'x').data(), 400);
          // Stays in here, because the server hangs up on a provider that returns without sending anything.
          while (stuck_) std::this_thread::sleep_for(10ms);
          return false;
        });
      } else if (!folder.empty()) {
        response.set_file_content((folder / request.matches[1].str()).string(), "application/octet-stream");
      } else {
        response.status = 404;
      }
    });
    port_ = server_.bind_to_any_port("127.0.0.1");
    thread_ = std::thread([this] { server_.listen_after_bind(); });
    server_.wait_until_ready();
  }
  ~Hub() {
    stuck_ = false;
    server_.stop();
    thread_.join();
  }
  DownloadOptions options() const {
    return {.server = "http://127.0.0.1:" + std::to_string(port_), .retry_wait = 1ms};
  }
  std::atomic<bool> stuck_ = false;

 private:
  httplib::Server server_;
  std::thread thread_;
  int port_ = 0;
};

json model_named(const RunningServer& running, const std::string& name) {
  const json list = json::parse(running.client().Get("/api/models")->body);
  for (const json& model : list["models"]) {
    if (model["name"] == name) return model;
  }
  ADD_FAILURE() << "no model called " << name;
  return {};
}

std::string naming(const std::string& model) { return json{{"model", model}}.dump(); }

class ModelsApi : public ServerTest {
 protected:
  bool becomes(const RunningServer& running, const std::string& name, const std::string& status) {
    return within(20s, [&] { return model_named(running, name)["status"] == status; });
  }
};

TEST_F(ModelsApi, ListsWhatHomefireCanUse) {
  const RunningServer running;
  const json list = json::parse(running.client().Get("/api/models")->body);
  EXPECT_EQ(list["computer_memory_bytes"], computer_memory());
  EXPECT_EQ(list["models"].size(), known_models().size());
  for (const json& model : list["models"]) {
    EXPECT_EQ(model["status"], "not_installed");
    EXPECT_EQ(model["loaded"], false);
    EXPECT_EQ(model["downloaded_bytes"], 0);
    EXPECT_GT(model["memory_bytes"], 0);
    EXPECT_EQ(model["fits"], fits_in_memory(model["memory_bytes"]));
    EXPECT_FALSE(model.contains("message"));
  }
  constexpr double numbers_in_the_small_model = 134'515'008;
  EXPECT_NEAR(model_named(running, small)["memory_bytes"], 1.125 * numbers_in_the_small_model, 1e5) << "8 bits, and 32 for the scale of each block";
}

TEST_F(ModelsApi, FollowsADownloadAndStopsIt) {
  Hub hub;
  hub.stuck_ = true;
  const RunningServer running(hub.options());
  auto client = running.client();
  const auto started = client.Post("/api/models/download", naming(small), json_type);
  EXPECT_EQ(started->status, 202);
  EXPECT_EQ(json::parse(started->body)["status"], "downloading");
  EXPECT_EQ(client.Post("/api/models/download", naming(small), json_type)->status, 202) << "it is already on its way";
  expect_error(client.Post("/api/models/download", naming(medium), json_type), 409, "already_downloading");
  expect_error(client.Post("/api/models/load", naming(small), json_type), 404, "not_installed");

  EXPECT_EQ(client.Delete("/api/models/download")->status, 204);
  EXPECT_EQ(model_named(running, small)["status"], "not_installed");
  EXPECT_EQ(model_named(running, small).value("message", ""), "") << "it was stopped on purpose";
  EXPECT_EQ(client.Delete("/api/models/download")->status, 204) << "nothing to stop is fine too";
}

TEST_F(ModelsApi, SaysWhyADownloadFailed) {
  Hub hub;
  const RunningServer running(hub.options());
  auto client = running.client();
  EXPECT_EQ(client.Post("/api/models/download", naming(small), json_type)->status, 202);
  EXPECT_TRUE(becomes(running, small, "not_installed"));
  EXPECT_NE(model_named(running, small)["message"].get<std::string>().find("404"), std::string::npos);
  EXPECT_FALSE(model_named(running, medium).contains("message"));
  hub.stuck_ = true;
  EXPECT_FALSE(json::parse(client.Post("/api/models/download", naming(small), json_type)->body).contains("message")) << "a new try";
}

TEST_F(ModelsApi, RefusesWhatMakesNoSense) {
  const RunningServer running;
  auto client = running.client();
  for (const std::string path : {"/api/models/download", "/api/models/load"}) {
    for (const std::string body : {"", "[]", "{}", R"({"model": 1})", R"({"model": "x", "other": 1})", R"({"name": "x"})"}) {
      SCOPED_TRACE(path + body);
      expect_error(client.Post(path, body, json_type), 400, "invalid_request");
    }
    expect_error(client.Post(path, naming("GPT-5"), json_type), 404, "not_found");
    expect_error(client.Post(path, naming(small), "text/plain"), 415, "not_json");
  }
  expect_error(client.Delete("/api/models/GPT-5"), 404, "not_found");
  expect_error(client.Delete("/api/models/..%2F..%2Fchats"), 404, "not_found");
}

TEST_F(ModelsApi, SaysWhyAModelCouldNotBeLoaded) {
  const fs::path folder = models_folder() / small;
  fs::create_directories(folder);
  std::ofstream(folder / "model.safetensors") << "damaged";
  const RunningServer running;
  auto client = running.client();
  EXPECT_EQ(model_named(running, small)["status"], "installed");
  const auto again = client.Post("/api/models/download", naming(small), json_type);
  EXPECT_EQ(json::parse(again->body)["status"], "installed") << "it looks complete, so there is nothing to download";
  EXPECT_EQ(client.Post("/api/models/load", naming(small), json_type)->status, 202);
  const auto health = [&] { return json::parse(client.Get("/health")->body); };
  EXPECT_TRUE(within(5s, [&] { return health()["status"] == "failed"; }));
  EXPECT_EQ(health()["model"], small);
  EXPECT_FALSE(health()["message"].get<std::string>().empty());

  EXPECT_EQ(client.Delete("/api/models/" + small)->status, 204);
  EXPECT_EQ(health()["status"], "no_model");
  EXPECT_FALSE(fs::exists(folder));
}

class RealModel : public ServerTest, public ::testing::WithParamInterface<TestModel> {};
INSTANTIATE_TEST_SUITE_P(NeedsDownload, RealModel, downloaded_models);

// The whole way, from a computer without a model to an answer and back.
TEST_P(RealModel, IsDownloadedLoadedUsedAndDeleted) {
  if (!fs::exists(GetParam().folder / "model.safetensors")) GTEST_SKIP() << "The model isn't here.";
  const Hub hub(GetParam().folder);
  const RunningServer running(hub.options());
  auto client = running.client();
  const auto health = [&] { return json::parse(client.Get("/health")->body); };

  EXPECT_EQ(client.Post("/api/models/download", naming(small), json_type)->status, 202);
  EXPECT_TRUE(within(60s, [&] { return model_named(running, small)["status"] != "downloading"; }));
  json model = model_named(running, small);
  EXPECT_EQ(model["status"], "installed") << model;
  EXPECT_EQ(model["downloaded_bytes"], model["download_bytes"]);
  EXPECT_EQ(model["loaded"], false);
  const auto again = client.Post("/api/models/download", naming(small), json_type);
  EXPECT_EQ(again->status, 202);
  EXPECT_EQ(json::parse(again->body)["status"], "installed") << "there is nothing left to do";

  const auto loading = client.Post("/api/models/load", naming(small), json_type);
  EXPECT_EQ(loading->status, 202);
  EXPECT_EQ(json::parse(loading->body)["model"], small);
  EXPECT_TRUE(within(30s, [&] { return health()["status"] == "ready"; })) << health();
  EXPECT_EQ(model_named(running, small)["loaded"], true);
  // What the list says about the memory comes from the size of the file. This is what it really is.
  EXPECT_NEAR(model["memory_bytes"].get<double>(), static_cast<double>(ModelFiles(GetParam().folder).memory(cpu::usual_precision())), 1e5);

  const json question = {{"messages", {{{"role", "user"}, {"content", "What is the capital of France?"}}}}, {"temperature", 0}};
  const auto answer = client.Post("/v1/chat/completions", question.dump(), json_type);
  EXPECT_NE(answer->body.find("Paris"), std::string::npos) << answer->body;

  EXPECT_EQ(client.Delete("/api/models/" + small)->status, 204);
  EXPECT_EQ(health()["status"], "no_model");
  model = model_named(running, small);
  EXPECT_EQ(model["status"], "not_installed");
  EXPECT_EQ(model["downloaded_bytes"], 0);
  EXPECT_EQ(client.Post("/v1/chat/completions", question.dump(), json_type)->status, 503);
}

}  // namespace
}  // namespace homefire::test
