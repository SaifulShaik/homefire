// Downloads from a small web server on this computer that stands in for Hugging Face and can misbehave
// in the ways real servers and connections do.

#include "loader/download.h"
#include "loader/downloader.h"

#include "core/error.h"
#include "core/paths.h"
#include "core/sha256.h"
#include "support/temporary.h"

#include <gtest/gtest.h>
#include <httplib.h>

#include <atomic>
#include <fstream>
#include <iterator>
#include <mutex>
#include <random>
#include <thread>

namespace homefire::test {
namespace {

namespace fs = std::filesystem;

std::string checksum_of(const std::string& content) {
  Sha256 checksum;
  checksum.update(std::as_bytes(std::span(content)));
  return checksum.finish();
}

std::string read_file(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

class Download : public ::testing::Test {
 protected:
  void SetUp() override {
    std::mt19937 random(1);
    weights_.resize(3'000'000);
    for (char& c : weights_) c = static_cast<char>(random());
    checksums_ = {checksum_of(config_), checksum_of(weights_)};
    files_ = {{"config.json", config_.size(), checksums_[0]}, {"model.safetensors", weights_.size(), checksums_[1]}};
    model_ = {"small-model", "owner/small-model", "abc123", 1, files_};

    server_.Get("/owner/small-model/resolve/abc123/(.+)", [this](const httplib::Request& request, httplib::Response& response) {
      answer(request, response);
    });
    options_.server = "http://127.0.0.1:" + std::to_string(server_.bind_to_any_port("127.0.0.1"));
    options_.retry_wait = std::chrono::milliseconds(1);
    server_thread_ = std::thread([this] { server_.listen_after_bind(); });
    server_.wait_until_ready();

    folder_ = temporary_path(::testing::UnitTest::GetInstance()->current_test_info()->name());
    fs::remove_all(folder_);
  }

  void TearDown() override {
    server_.stop();
    server_thread_.join();
    fs::remove_all(folder_);
  }

  void answer(const httplib::Request& request, httplib::Response& response) {
    const std::string name = request.matches[1];
    {
      const std::lock_guard lock(mutex_);
      requests_.push_back(name + " " + request.get_header_value("Range"));
    }
    if (busy_answers_ > 0) {
      --busy_answers_;
      response.status = 503;
      return;
    }
    if (missing_) {
      response.status = 404;
      return;
    }
    if (ignore_ranges_) response.status = 200;
    std::string content = name == "config.json" ? config_ : weights_;
    if (damage_ && name == "model.safetensors") content[1'234'567] ^= 1;
    if (too_long_ && name == "model.safetensors") content += content;
    response.set_content_provider(
        content.size(), "application/octet-stream",
        [this, content](std::size_t offset, std::size_t length, httplib::DataSink& sink) {
          // Small pieces, so that a stop or a cut lands in the middle of the file.
          const std::size_t size = std::min<std::size_t>(length, 50'000);
          if (slow_) std::this_thread::sleep_for(std::chrono::milliseconds(10));
          if (cut_after_ > 0 && offset + size > cut_after_) {
            cut_after_ = 0;
            return false;
          }
          return sink.write(content.data() + offset, size);
        });
  }

  std::vector<std::string> requests() {
    const std::lock_guard lock(mutex_);
    return requests_;
  }

  bool download() { return download_model(model_, folder_, options_); }

  std::string error_from_download() {
    try {
      download();
    } catch (const Error& problem) {
      return problem.what();
    }
    return "no error";
  }

  void expect_complete() {
    EXPECT_EQ(read_file(folder_ / "config.json"), config_);
    EXPECT_TRUE(read_file(folder_ / "model.safetensors") == weights_);
    EXPECT_EQ(std::distance(fs::directory_iterator(folder_), {}), 2) << "a temporary file was left behind";
  }

  const std::string config_ = R"({"hidden_size": 576})";
  std::string weights_;
  std::vector<std::string> checksums_;
  std::vector<ModelFile> files_;
  KnownModel model_;
  DownloadOptions options_;
  fs::path folder_;

  std::atomic<int> busy_answers_ = 0;
  std::atomic<bool> missing_ = false, ignore_ranges_ = false, damage_ = false, too_long_ = false, slow_ = false;
  std::atomic<std::size_t> cut_after_ = 0;

 private:
  httplib::Server server_;
  std::thread server_thread_;
  std::mutex mutex_;
  std::vector<std::string> requests_;
};

TEST_F(Download, SavesEveryFileAndReportsProgress) {
  std::vector<std::uint64_t> seen;
  options_.on_progress = [&](const DownloadProgress& progress) {
    EXPECT_EQ(progress.total, config_.size() + weights_.size());
    seen.push_back(progress.done);
    return true;
  };
  EXPECT_TRUE(download());
  expect_complete();
  EXPECT_TRUE(std::ranges::is_sorted(seen));
  EXPECT_GT(seen.size(), 2u);
}

TEST_F(Download, FetchesNothingTwice) {
  EXPECT_TRUE(download());
  EXPECT_TRUE(download());
  EXPECT_EQ(requests().size(), 2u);
}

TEST_F(Download, ContinuesWhereItWasStopped) {
  options_.on_progress = [](const DownloadProgress& progress) { return progress.done < 1'000'000; };
  EXPECT_FALSE(download());
  EXPECT_FALSE(fs::exists(folder_ / "model.safetensors"));
  const auto arrived = fs::file_size(folder_ / "model.safetensors.part");
  EXPECT_GE(arrived, 900'000u);
  EXPECT_LT(arrived, weights_.size());

  options_.on_progress = [&](const DownloadProgress& progress) {
    EXPECT_GE(progress.done, arrived);
    return true;
  };
  EXPECT_TRUE(download());
  EXPECT_EQ(requests().back(), "model.safetensors bytes=" + std::to_string(arrived) + "-");
  EXPECT_EQ(requests().size(), 3u);
  expect_complete();
}

TEST_F(Download, ContinuesByItselfWhenTheConnectionDrops) {
  cut_after_ = 2'000'000;
  EXPECT_TRUE(download());
  ASSERT_EQ(requests().size(), 3u);
  EXPECT_TRUE(requests()[2].starts_with("model.safetensors bytes=")) << requests()[2];
  expect_complete();
}

TEST_F(Download, StartsOverIfTheServerOnlySendsWholeFiles) {
  fs::create_directories(folder_);
  std::ofstream(folder_ / "model.safetensors.part", std::ios::binary) << weights_.substr(0, 700'000);
  ignore_ranges_ = true;
  EXPECT_TRUE(download());
  ASSERT_EQ(requests().size(), 3u);
  EXPECT_EQ(requests()[1], "model.safetensors bytes=700000-");
  EXPECT_EQ(requests()[2], "model.safetensors ") << "the last request should ask for the whole file";
  expect_complete();
}

TEST_F(Download, TriesAgainWhenTheServerIsBusy) {
  busy_answers_ = 3;
  EXPECT_TRUE(download());
  EXPECT_EQ(requests().size(), 5u);
  expect_complete();
}

TEST_F(Download, ThrowsAwayADamagedFile) {
  damage_ = true;
  EXPECT_NE(error_from_download().find("model.safetensors arrived damaged"), std::string::npos);
  EXPECT_FALSE(fs::exists(folder_ / "model.safetensors"));
  EXPECT_FALSE(fs::exists(folder_ / "model.safetensors.part"));

  damage_ = false;
  EXPECT_TRUE(download());
  expect_complete();
}

TEST_F(Download, NoticesDamageFromAnEarlierRun) {
  fs::create_directories(folder_);
  std::string damaged = weights_.substr(0, 700'000);
  damaged[5] ^= 1;
  std::ofstream(folder_ / "model.safetensors.part", std::ios::binary) << damaged;
  EXPECT_NE(error_from_download().find("arrived damaged"), std::string::npos);
  EXPECT_TRUE(download());
  expect_complete();
}

TEST_F(Download, ReplacesAFileThatHasChanged) {
  EXPECT_TRUE(download());
  std::string changed = weights_;
  changed[100] ^= 1;
  std::ofstream(folder_ / "model.safetensors", std::ios::binary) << changed;
  EXPECT_TRUE(download());
  expect_complete();
}

TEST_F(Download, RefusesMoreDataThanExpected) {
  too_long_ = true;
  options_.on_progress = [](const DownloadProgress& progress) {
    EXPECT_LE(progress.done, progress.total) << "it should stop at the expected size, not fill the disk";
    return true;
  };
  // From a slow server, exactly the right file arrives first, and only then comes more.
  for (const bool slow : {false, true}) {
    slow_ = slow;
    EXPECT_NE(error_from_download().find("arrived damaged"), std::string::npos) << (slow ? "slow" : "fast");
    EXPECT_FALSE(fs::exists(folder_ / "model.safetensors.part"));
    EXPECT_FALSE(fs::exists(folder_ / "model.safetensors"));
  }
}

// Two at once would write into the same unfinished file.
TEST_F(Download, RefusesASecondDownloadOfTheSameModel) {
  std::string second_answer;
  options_.on_progress = [&](const DownloadProgress&) {
    if (!second_answer.empty()) return true;
    second_answer = "accepted";
    try {
      download_model(model_, folder_, {.server = options_.server});
    } catch (const Error& problem) {
      second_answer = problem.what();
    }
    return true;
  };
  EXPECT_TRUE(download());
  EXPECT_NE(second_answer.find("already being downloaded"), std::string::npos) << second_answer;
  expect_complete();
  EXPECT_TRUE(download()) << "the lock should be gone once a download has ended";
}

TEST_F(Download, ExplainsWhatWentWrong) {
  missing_ = true;
  EXPECT_NE(error_from_download().find("404"), std::string::npos) << error_from_download();
  EXPECT_LE(requests().size(), 2u) << "a missing file isn't worth another try";

  options_.server = "http://127.0.0.1:1";  // nothing listens there
  EXPECT_NE(error_from_download().find("next try continues"), std::string::npos) << error_from_download();

  options_.server = "http://example.com";
  EXPECT_NE(error_from_download().find("http"), std::string::npos) << error_from_download();

  files_[1].size = std::uint64_t{1} << 60;
  EXPECT_NE(error_from_download().find("enough free disk space"), std::string::npos) << error_from_download();
}

TEST(Catalog, FindsModelsWithOrWithoutTheOwner) {
  EXPECT_EQ(find_known_model("SmolLM2-360M-Instruct").name, "SmolLM2-360M-Instruct");
  EXPECT_EQ(find_known_model("HuggingFaceTB/SmolLM2-1.7B-Instruct").name, "SmolLM2-1.7B-Instruct");
  EXPECT_THROW(find_known_model(""), Error);
  for (const KnownModel& model : known_models()) {
    EXPECT_EQ(model.revision.size(), 40u);
    EXPECT_EQ(model.files.size(), 4u);
    for (const ModelFile& file : model.files) EXPECT_EQ(file.sha256.size(), 64u) << file.name;
  }
}

TEST_F(Download, KnowsHowMuchIsThere) {
  EXPECT_EQ(downloaded_size(model_, folder_), 0u);
  cut_after_ = 1'000'000;
  std::uint64_t latest = 0;
  options_.on_progress = [&](const DownloadProgress& progress) {
    latest = progress.done;
    return progress.done < 900'000;
  };
  EXPECT_FALSE(download());
  EXPECT_GE(latest, 900'000u);
  EXPECT_EQ(downloaded_size(model_, folder_), latest) << "an unfinished file counts too";
  options_.on_progress = [](const DownloadProgress&) { return true; };
  EXPECT_TRUE(download());
  EXPECT_EQ(downloaded_size(model_, folder_), model_.size());
}

TEST_F(Download, CanBeStoppedWhileItChecksWhatIsThere) {
  options_.on_progress = [](const DownloadProgress& progress) { return progress.done < 2'500'000; };
  EXPECT_FALSE(download());
  const auto before = requests().size();
  int checks = 0;
  options_.on_progress = [&](const DownloadProgress& progress) { return !progress.checking || ++checks < 2; };
  EXPECT_FALSE(download());
  EXPECT_EQ(checks, 2);
  EXPECT_EQ(requests().size(), before) << "the server wasn't asked for anything";
  options_.on_progress = [](const DownloadProgress&) { return true; };
  EXPECT_TRUE(download());
  expect_complete();
}

TEST_F(Download, DeletesOnlyTheModel) {
  EXPECT_NO_THROW(delete_model(model_, folder_)) << "nothing is there yet";
  EXPECT_TRUE(download());
  std::ofstream(folder_ / "model.safetensors.part") << "from another try";
  std::ofstream(folder_ / "my notes.txt") << "important";
  delete_model(model_, folder_);
  EXPECT_EQ(read_file(folder_ / "my notes.txt"), "important");
  EXPECT_EQ(std::distance(fs::directory_iterator(folder_), {}), 1);

  fs::remove(folder_ / "my notes.txt");
  EXPECT_TRUE(download());
  delete_model(model_, folder_);
  EXPECT_FALSE(fs::exists(folder_));
}

TEST_F(Download, RunsInTheBackground) {
  const PrivateHome home;
  folder_ = models_folder() / model_.name;
  const KnownModel other = {"other-model", "owner/other-model", "abc123", 1, files_};
  Downloader downloader(options_);
  const auto wait_until_done = [&] {
    for (int i = 0; i < 5000 && !downloader.running().empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    return downloader.running().empty();
  };

  slow_ = true;
  EXPECT_TRUE(downloader.start(model_));
  EXPECT_EQ(downloader.running(), "small-model");
  EXPECT_TRUE(downloader.start(model_)) << "it is being downloaded, so that is fine";
  EXPECT_FALSE(downloader.start(other)) << "one at a time";
  while (downloaded_size(model_, folder_) < 300'000) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  downloader.stop();
  EXPECT_EQ(downloader.running(), "");
  EXPECT_EQ(downloader.problem("small-model"), "") << "it was stopped on purpose";
  const auto kept = downloaded_size(model_, folder_);
  EXPECT_GE(kept, 300'000u);
  EXPECT_LT(kept, model_.size());

  slow_ = false;
  EXPECT_TRUE(downloader.start(model_));
  EXPECT_TRUE(wait_until_done());
  expect_complete();
  EXPECT_EQ(requests().back().find("model.safetensors bytes="), 0u) << "it went on where it had stopped";

  EXPECT_TRUE(downloader.start(other));  // the server doesn't have this one
  EXPECT_TRUE(wait_until_done());
  EXPECT_NE(downloader.problem("other-model").find("404"), std::string::npos) << downloader.problem("other-model");
  EXPECT_EQ(downloader.problem("small-model"), "");
}

}  // namespace
}  // namespace homefire::test
