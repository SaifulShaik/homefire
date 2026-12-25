#pragma once

#include <filesystem>
#include <gtest/gtest.h>
#include <ostream>

namespace homefire::test {

// A model to test with, together with its known-correct answers from scripts/make_reference.py.
struct TestModel {
  std::filesystem::path folder;
  bool downloaded;  // true for a real model, which isn't part of the repository
};

// GoogleTest uses this to name each test after its model.
inline void PrintTo(const TestModel& model, std::ostream* out) { *out << model.folder.filename().string(); }

// A test that runs once per model, and is skipped for a model that would have to be downloaded first.
class ModelTest : public ::testing::TestWithParam<TestModel> {
 protected:
  void SetUp() override {
    if (GetParam().downloaded && !std::filesystem::exists(answers())) {
      GTEST_SKIP() << "No answers in " << answers() << ". scripts/README.md says how to make them.";
    }
  }

  std::filesystem::path folder() const { return GetParam().folder; }
  std::filesystem::path answers() const { return folder() / "reference"; }
};

inline const auto tiny_models = ::testing::Values(TestModel{HOMEFIRE_TEST_DATA "/tiny-grouped-tied", false},
                                                  TestModel{HOMEFIRE_TEST_DATA "/tiny-full-untied", false});
inline const auto downloaded_models = ::testing::Values(TestModel{HOMEFIRE_MODELS "/SmolLM2-135M-Instruct", true});

}  // namespace homefire::test
