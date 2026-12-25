#include "tokenizer/text_stream.h"

#include "core/error.h"
#include "core/utf8.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace homefire {
namespace {

// How many characters at the end of the text are also the start of this stop string.
std::size_t overlap(std::string_view text, std::string_view stop) {
  std::size_t size = std::min(text.size(), stop.size() - 1);
  while (!text.ends_with(stop.substr(0, size))) --size;
  return size;
}

}  // namespace

TextStream::TextStream(const Tokenizer& tokenizer, std::vector<std::string> stop_strings)
    : tokenizer_(tokenizer), stop_strings_(std::move(stop_strings)) {
  for (const std::string& stop : stop_strings_) {
    if (stop.empty()) throw Error("A stop text can't be empty.");
    if (valid_utf8(stop) != stop) throw Error("A stop text has to be valid UTF-8.");
  }
}

std::string TextStream::add(TokenId token) {
  if (stopped_) return "";
  if (!tokenizer_.is_special(token)) bytes_ += tokenizer_.bytes_of(token);
  const std::size_t complete = bytes_.size() - unfinished_bytes(bytes_);
  held_ += valid_utf8(std::string_view(bytes_).substr(0, complete));
  bytes_.erase(0, complete);

  std::size_t certain = held_.size();
  for (const std::string& stop : stop_strings_) {
    if (const auto found = held_.find(stop); found != std::string::npos) {
      stopped_ = true;
      certain = std::min(certain, found);
    }
  }
  if (!stopped_) {
    for (const std::string& stop : stop_strings_) certain = std::min(certain, held_.size() - overlap(held_, stop));
  }
  std::string text = held_.substr(0, certain);
  held_.erase(0, certain);
  return text;
}

std::string TextStream::finish() { return stopped_ ? "" : std::exchange(held_, ""); }

}  // namespace homefire
