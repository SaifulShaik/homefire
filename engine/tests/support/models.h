#pragma once

#include "cpu/instructions.h"
#include "support/reference.h"

#include <filesystem>
#include <gtest/gtest.h>
#include <map>
#include <ostream>
#include <string>
#include <vector>

namespace homefire::test {

// Does a check with every version of the innermost loops that this processor can run.
template <typename Check>
void with_all_instructions(Check check) {
  for (const cpu::Instructions* version : cpu::available_instructions()) {
    SCOPED_TRACE(version->name);
    cpu::set_instructions(version->name);
    check();
  }
  cpu::set_instructions(cpu::available_instructions().front()->name);
}

// A model to test with, together with its known-correct answers from scripts/make_reference.py.
struct TestModel {
  std::filesystem::path folder;
  bool downloaded;  // true for a real model, which isn't part of the repository
};

// GoogleTest uses this to name each test after its model.
inline void PrintTo(const TestModel& model, std::ostream* out) { *out << model.folder.filename().string(); }

// Why a test has to be skipped, or nothing if it can run.
inline std::string missing_answers(const TestModel& model) {
  const auto answers = model.folder / "reference";
  if (!model.downloaded || std::filesystem::exists(answers)) return "";
  return "No answers in " + answers.string() + ". scripts/README.md says how to make them.";
}

// A test that runs once per model, and is skipped for a model that would have to be downloaded first.
class ModelTest : public ::testing::TestWithParam<TestModel> {
 protected:
  void SetUp() override {
    if (const auto reason = missing_answers(GetParam()); !reason.empty()) GTEST_SKIP() << reason;
  }

  std::filesystem::path folder() const { return GetParam().folder; }
  std::filesystem::path answers() const { return folder() / "reference"; }
};

inline const std::vector<TestModel> tiny_model_list = {{HOMEFIRE_TEST_DATA "/tiny-grouped-tied", false},
                                                       {HOMEFIRE_TEST_DATA "/tiny-full-untied", false}};
inline const std::vector<TestModel> downloaded_model_list = {{HOMEFIRE_MODELS "/SmolLM2-135M-Instruct", true}};
inline const auto tiny_models = ::testing::ValuesIn(tiny_model_list);
inline const auto downloaded_models = ::testing::ValuesIn(downloaded_model_list);

// The prompts that scripts/make_reference.py has answers for. A test makes sure that none is missing here.
inline std::vector<std::string> prompt_names(const TestModel& model) {
  if (!model.downloaded) return {"long", "one_token", "short"};
  return {"chat", "chat_own_system", "code", "emoji", "long", "non_english", "numbers", "plain", "spaces"};
}

struct TestPrompt {
  TestModel model;
  std::string name;
};

inline void PrintTo(const TestPrompt& prompt, std::ostream* out) {
  PrintTo(prompt.model, out);
  *out << '/' << prompt.name;
}

// A test that runs once for every prompt of every model. Slow ones use this, so that they can run side by
// side.
class PromptTest : public ::testing::TestWithParam<TestPrompt> {
 protected:
  void SetUp() override {
    if (const auto reason = missing_answers(GetParam().model); !reason.empty()) GTEST_SKIP() << reason;
    answers_ = read_arrays(folder() / "reference" / (GetParam().name + ".safetensors"));
  }

  std::filesystem::path folder() const { return GetParam().model.folder; }
  const std::map<std::string, Array>& answers() const { return answers_; }

  template <typename Token>
  std::vector<Token> tokens(const std::string& array) const {
    const auto& ids = answers_.at(array).ints;
    return {ids.begin(), ids.end()};
  }

 private:
  std::map<std::string, Array> answers_;
};

inline std::vector<TestPrompt> prompts_of(const std::vector<TestModel>& models) {
  std::vector<TestPrompt> result;
  for (const TestModel& model : models) {
    for (const std::string& name : prompt_names(model)) result.push_back({model, name});
  }
  return result;
}
inline const auto tiny_prompts = ::testing::ValuesIn(prompts_of(tiny_model_list));
inline const auto downloaded_prompts = ::testing::ValuesIn(prompts_of(downloaded_model_list));

}  // namespace homefire::test
