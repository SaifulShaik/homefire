#include "loader/safetensors.h"

#include "core/error.h"

#include <gtest/gtest.h>

#include <cstring>
#include <fstream>
#include <numeric>

namespace homefire::test {
namespace {

using Bytes = std::vector<std::byte>;

const std::string good_header =
    R"({"__metadata__":{"format":"pt"},)"
    R"("a":{"dtype":"F32","shape":[2,3],"data_offsets":[0,24]},)"
    R"("b":{"dtype":"BF16","shape":[4],"data_offsets":[24,32]}})";

Bytes make_file(std::uint64_t header_size, const std::string& header, std::size_t number_bytes) {
  Bytes file(sizeof header_size + header.size() + number_bytes);
  std::memcpy(file.data(), &header_size, sizeof header_size);
  std::memcpy(file.data() + sizeof header_size, header.data(), header.size());
  return file;
}

Bytes make_file(const std::string& header, std::size_t number_bytes) {
  return make_file(header.size(), header, number_bytes);
}

// What the reader makes of a file: the reason it was refused, or "accepted".
std::string answer_to(const Bytes& file) {
  try {
    // Touches every byte it was given. A tensor reaching past the end would be caught by the sanitizers.
    for (const auto& [name, tensor] : parse_safetensors(file)) {
      std::accumulate(tensor.bytes.begin(), tensor.bytes.end(), std::byte{}, std::bit_xor<>());
    }
  } catch (const Error& problem) {
    return problem.what();
  }
  return "accepted";
}

TEST(Safetensors, FindsEachTensor) {
  const Bytes file = make_file(good_header, 32);
  const auto tensors = parse_safetensors(file);
  ASSERT_EQ(tensors.size(), 2u);
  EXPECT_EQ(tensors.at("a").type, DType::f32);
  EXPECT_EQ(tensors.at("a").shape, (std::vector<std::int64_t>{2, 3}));
  EXPECT_EQ(tensors.at("a").count(), 6u);
  EXPECT_EQ(tensors.at("b").type, DType::bf16);
  EXPECT_EQ(tensors.at("b").bytes.data(), file.data() + file.size() - 8);
}

TEST(Safetensors, SaysWhatIsWrongWithADamagedFile) {
  const auto one = [](const std::string& entry) { return "{\"a\":" + entry + "}"; };
  const struct {
    Bytes file;
    const char* expected;  // part of the message
  } cases[] = {
      {{}, "too short"},
      {Bytes(7), "too short"},
      {make_file(good_header.size() + 33, good_header, 32), "header is cut off"},
      {make_file(~std::uint64_t{0}, good_header, 32), "header is cut off"},
      {make_file(0, "", 0), "header can't be read"},
      {make_file("not json", 32), "header can't be read"},
      {make_file("[1,2]", 32), "header can't be read"},
      {make_file(good_header, 31), "b lies outside the file"},
      {make_file(good_header, 33), "belong to no tensor"},
      {make_file(one("5"), 0), "a has no type"},
      {make_file(one(R"({"dtype":"I64","shape":[1],"data_offsets":[0,8]})"), 8), "only F32, F16 and BF16"},
      {make_file(one(R"({"dtype":"F32","data_offsets":[0,4]})"), 4), "a has no shape"},
      {make_file(one(R"({"dtype":"F32","shape":1,"data_offsets":[0,4]})"), 4), "a has no shape"},
      {make_file(one(R"({"dtype":"F32","shape":[-1],"data_offsets":[0,4]})"), 4), "impossible shape"},
      {make_file(one(R"({"dtype":"F32","shape":[1.5],"data_offsets":[0,4]})"), 4), "impossible shape"},
      {make_file(one(R"({"dtype":"F32","shape":[1]})"), 4), "a has no data_offsets"},
      {make_file(one(R"({"dtype":"F32","shape":[1],"data_offsets":[0]})"), 4), "a lies outside the file"},
      {make_file(one(R"({"dtype":"F32","shape":[1],"data_offsets":[4,0]})"), 4), "a lies outside the file"},
      {make_file(one(R"({"dtype":"F32","shape":[1],"data_offsets":[4,8]})"), 4), "a lies outside the file"},
      {make_file(one(R"({"dtype":"F32","shape":[2],"data_offsets":[0,4]})"), 8), "doesn't match its shape"},
      // 2^62 float32 numbers take 2^64 bytes, which overflows to 0 if nobody checks.
      {make_file(one(R"({"dtype":"F32","shape":[4611686018427387904],"data_offsets":[0,0]})"), 0), "larger than the file"},
      {make_file(one(R"({"dtype":"F32","shape":[4294967296,4294967296],"data_offsets":[0,0]})"), 8), "larger than the file"},
      {make_file(R"({"a":{"dtype":"F32","shape":[1],"data_offsets":[0,4]},"b":{"dtype":"F32","shape":[1],"data_offsets":[0,4]}})", 4), "overlap or leave a gap"},
      {make_file(R"({"a":{"dtype":"F32","shape":[1],"data_offsets":[0,4]},"b":{"dtype":"F32","shape":[1],"data_offsets":[8,12]}})", 12), "overlap or leave a gap"},
  };
  for (const auto& [file, expected] : cases) {
    const std::string answer = answer_to(file);
    EXPECT_NE(answer.find(expected), std::string::npos) << "expected '" << expected << "' but got '" << answer << "'";
  }
}

// The file may be damaged in ways nobody thought of. Whatever happens, the answer has to be an Error.
TEST(Safetensors, NeverCrashesOnDamage) {
  const Bytes good = make_file(good_header, 32);
  ASSERT_EQ(answer_to(good), "accepted");

  for (std::size_t length = 0; length < good.size(); ++length) {
    EXPECT_NE(answer_to(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(length))), "accepted") << length;
  }
  // Every possible one-byte change to the header and the length in front of it. Some are harmless.
  int refused = 0;
  for (std::size_t i = 0; i < sizeof(std::uint64_t) + good_header.size(); ++i) {
    for (int value = 0; value < 256; ++value) {
      Bytes changed = good;
      changed[i] = static_cast<std::byte>(value);
      refused += answer_to(changed) != "accepted";
    }
  }
  EXPECT_GT(refused, 10'000);
}

TEST(Safetensors, NamesTheFileAndTheRemedy) {
  const auto path = std::filesystem::path(::testing::TempDir()) / "homefire-damaged.safetensors";
  std::ofstream(path, std::ios::binary) << "nothing useful";
  try {
    SafetensorsFile file(path);
    ADD_FAILURE() << "a damaged file was accepted";
  } catch (const Error& problem) {
    const std::string message = problem.what();
    EXPECT_NE(message.find(path.string()), std::string::npos) << message;
    EXPECT_NE(message.find("downloading the model again"), std::string::npos) << message;
  }
  std::filesystem::remove(path);
  EXPECT_THROW(SafetensorsFile{path}, Error);
  EXPECT_THROW(SafetensorsFile{path.parent_path()}, Error);
}

}  // namespace
}  // namespace homefire::test
