#pragma once

#include "server/server.h"
#include "support/models.h"
#include "support/temporary.h"

#include <gtest/gtest.h>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <functional>
#include <string>
#include <thread>
#include <utility>

namespace homefire::test {

using namespace std::chrono_literals;
using nlohmann::json;

inline const std::string tiny = HOMEFIRE_TEST_DATA "/tiny-grouped-tied";
inline const std::string json_type = "application/json";

inline bool within(std::chrono::milliseconds time, const std::function<bool()>& happened) {
  const auto end = std::chrono::steady_clock::now() + time;
  while (!happened()) {
    if (std::chrono::steady_clock::now() > end) return false;
    std::this_thread::sleep_for(2ms);
  }
  return true;
}

// An engine with its server, on any free port. Everything runs inside the test, but the requests go
// through the network like real ones.
class RunningServer {
 public:
  explicit RunningServer(DownloadOptions downloads = {}, EngineLimits limits = {})
      : engine(limits), server(engine, 0, std::move(downloads)), thread_([this] { server.run(); }) {}
  ~RunningServer() { stop(); }

  void load(const std::filesystem::path& folder) {
    engine.load(folder.filename().string(), folder);
    ASSERT_TRUE(within(10s, [&] { return engine.status().state == EngineStatus::State::ready; })) << engine.status().problem;
  }
  void stop() {
    engine.stop();
    server.stop();
    if (thread_.joinable()) thread_.join();
  }
  httplib::Client client() const { return httplib::Client("127.0.0.1", server.port()); }

  Engine engine;
  Server server;

 private:
  std::thread thread_;
};

inline void expect_error(const httplib::Result& result, int status, const std::string& code) {
  ASSERT_TRUE(result) << to_string(result.error());
  EXPECT_EQ(result->status, status) << result->body;
  EXPECT_EQ(result->get_header_value("Content-Type"), json_type);
  const json error = json::parse(result->body, nullptr, false);
  ASSERT_TRUE(error.is_object() && error.contains("error")) << result->body;
  EXPECT_EQ(error["error"]["code"], code);
  EXPECT_EQ(error["error"]["type"], status == 429 || status >= 500 ? "server_error" : "invalid_request_error");
  EXPECT_FALSE(error["error"]["message"].get<std::string>().empty());
}

// For every test that starts a server. It begins like a computer where nobody has used Homefire before.
class ServerTest : public ::testing::Test {
 protected:
  const PrivateHome home_;
};

}  // namespace homefire::test
