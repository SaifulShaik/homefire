#include "tokenizer/tokenizer.h"

#include "core/error.h"
#include "core/utf8.h"
#include "tokenizer/split.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>
#include <fstream>
#include <queue>
#include <tuple>

namespace homefire {
namespace {

using nlohmann::json;

constexpr TokenId no_token = -1;

bool is_off(const json& rules, const char* name) {
  const auto found = rules.find(name);
  return found == rules.end() || found->is_null() || *found == false;
}

// Every rule in the file has to be one that the code below follows. Ignoring one would give the model
// slightly wrong input, which only shows as slightly worse answers.
void check_rules(const json& rules) {
  const auto require = [](bool known, const char* what) {
    if (!known) throw Error(std::format("This model's tokenizer can't be used, because Homefire doesn't know its {}.", what));
  };
  const json& model = rules.at("model");
  require(model.at("type") == "BPE", "kind of vocabulary");
  for (const char* extra : {"dropout", "unk_token", "continuing_subword_prefix", "end_of_word_suffix", "fuse_unk",
                            "byte_fallback", "ignore_merges"}) {
    require(is_off(model, extra), extra);
  }
  for (const char* extra : {"normalizer", "post_processor", "truncation", "padding"}) {
    require(is_off(rules, extra), extra);
  }
  json splitting = rules.at("pre_tokenizer").value("pretokenizers", json::array());
  // This one only matters for reporting positions in the text, which Homefire doesn't do.
  for (json& step : splitting) step.erase("trim_offsets");
  require(splitting == json::parse(R"([{"type": "Digits", "individual_digits": true},
                                       {"type": "ByteLevel", "add_prefix_space": false, "use_regex": true}])"),
          "way of splitting text");
  require(rules.at("decoder").at("type") == "ByteLevel", "way of joining text");
  for (const json& token : rules.at("added_tokens")) {
    require(token.at("special") == true && is_off(token, "single_word") && is_off(token, "lstrip") &&
                is_off(token, "rstrip") && is_off(token, "normalized"),
            "kind of special tokens");
  }
}

// tokenizer.json shows every byte as a visible character. Printable ones stand for themselves, and the
// others are numbered from U+0100 on, in order. This undoes that.
std::string bytes_from(std::string_view written) {
  static const auto byte_of_character = [] {
    std::array<int, 324> bytes;
    bytes.fill(-1);
    std::size_t next = 256;
    for (std::size_t byte = 0; byte < 256; ++byte) {
      const bool printable = (byte >= '!' && byte <= '~') || (byte >= 0xA1 && byte != 0xAD);
      bytes[printable ? byte : next++] = static_cast<int>(byte);
    }
    return bytes;
  }();
  std::string bytes;
  while (!written.empty()) {
    const auto [code, size] = read_character(written);
    if (code >= byte_of_character.size() || byte_of_character[code] < 0) throw Error("it has an unknown character");
    bytes += static_cast<char>(byte_of_character[code]);
    written.remove_prefix(size);
  }
  return bytes;
}

std::uint64_t pair_of(TokenId left, TokenId right) {
  return std::uint64_t{static_cast<std::uint32_t>(left)} << 32 | static_cast<std::uint32_t>(right);
}

}  // namespace

Tokenizer::Tokenizer(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) throw Error(std::format("Can't open {}.", file.string()));
  json rules;
  try {
    rules = json::parse(in);
    check_rules(rules);
  } catch (const json::exception&) {
    throw Error(std::format("{} is damaged. Try downloading the model again.", file.string()));
  }

  try {
    const json& vocabulary = rules.at("model").at("vocab");
    const auto token_called = [&](const std::string& written) {
      const auto found = vocabulary.find(written);
      if (found == vocabulary.end()) throw Error("a rule uses an unknown token");
      return found->get<TokenId>();
    };

    bytes_.resize(vocabulary.size());
    for (const auto& [written, number] : vocabulary.items()) {
      const auto token = number.get<std::int64_t>();
      if (token < 0 || token >= size() || !bytes_[static_cast<std::size_t>(token)].empty() || written.empty()) {
        throw Error("its token numbers have a gap or a duplicate");
      }
      bytes_[static_cast<std::size_t>(token)] = bytes_from(written);
    }

    for (const json& added : rules.at("added_tokens")) {
      special_tokens_.push_back({added.at("content").get<std::string>(), added.at("id").get<TokenId>()});
      if (token_called(special_tokens_.back().text) != special_tokens_.back().token) {
        throw Error("its special tokens don't fit its vocabulary");
      }
    }
    std::ranges::stable_sort(special_tokens_, std::greater{}, [](const SpecialToken& s) { return s.text.size(); });

    token_of_byte_.fill(no_token);
    for (TokenId token = 0; token < size(); ++token) {
      const std::string& bytes = bytes_of(token);
      if (bytes.size() == 1 && !is_special(token)) token_of_byte_[static_cast<unsigned char>(bytes[0])] = token;
    }

    std::int32_t rank = 0;
    for (const json& merge : rules.at("model").at("merges")) {
      // Older files write a rule as "a b", newer ones as ["a", "b"].
      std::string left, right;
      if (merge.is_string()) {
        const auto text = merge.get<std::string>();
        const auto space = text.find(' ');
        if (space == std::string::npos) throw Error("a rule doesn't have two parts");
        left = text.substr(0, space);
        right = text.substr(space + 1);
      } else {
        left = merge.at(0).get<std::string>();
        right = merge.at(1).get<std::string>();
      }
      merges_.emplace(pair_of(token_called(left), token_called(right)), Merge{rank++, token_called(left + right)});
    }
  } catch (const std::exception& problem) {
    throw Error(std::format("{} is damaged: {}. Try downloading the model again.", file.string(), problem.what()));
  }
}

bool Tokenizer::is_special(TokenId token) const {
  return std::ranges::find(special_tokens_, token, &SpecialToken::token) != special_tokens_.end();
}

TokenId Tokenizer::special_token(std::string_view text) const {
  const auto found = std::ranges::find(special_tokens_, text, &SpecialToken::text);
  if (found == special_tokens_.end()) throw Error(std::format("This model has no {} token.", text));
  return found->token;
}

// Starts with one token per byte and then joins neighbours by the merge rules. The rule that comes first
// in the list always goes first, and where it fits more than once, the leftmost place does.
void Tokenizer::add_piece(std::string_view piece, std::vector<TokenId>& tokens) const {
  // A linked list, so that joining two parts doesn't mean moving all the others.
  struct Part {
    TokenId token;
    std::size_t previous;
    std::size_t next;
  };
  std::vector<Part> parts;
  for (const char c : piece) {
    // A few bytes have no token, such as some control characters. The Python library leaves them out too.
    const TokenId token = token_of_byte_[static_cast<unsigned char>(c)];
    if (token != no_token) parts.push_back({token, parts.size() - 1, parts.size() + 1});
  }

  struct Candidate {
    Merge merge;
    std::size_t place;
    std::uint64_t pair;
    bool operator>(const Candidate& other) const {
      return std::tie(merge.rank, place) > std::tie(other.merge.rank, other.place);
    }
  };
  std::priority_queue<Candidate, std::vector<Candidate>, std::greater<>> candidates;
  const auto pair_at = [&](std::size_t place) {
    const std::size_t next = parts[place].next;
    return next < parts.size() ? pair_of(parts[place].token, parts[next].token) : pair_of(no_token, no_token);
  };
  const auto consider = [&](std::size_t place) {
    if (place >= parts.size()) return;  // there is nothing before the first part
    const std::uint64_t pair = pair_at(place);
    if (const auto merge = merges_.find(pair); merge != merges_.end()) candidates.push({merge->second, place, pair});
  };

  for (std::size_t place = 0; place < parts.size(); ++place) consider(place);
  while (!candidates.empty()) {
    const Candidate best = candidates.top();
    candidates.pop();
    // One of the two may have been joined with something else in the meantime.
    if (pair_at(best.place) != best.pair) continue;
    Part& left = parts[best.place];
    Part& right = parts[left.next];
    left.token = best.merge.result;
    left.next = right.next;
    right.token = no_token;
    if (left.next < parts.size()) parts[left.next].previous = best.place;
    consider(left.previous);
    consider(best.place);
  }
  for (std::size_t place = 0; place < parts.size(); place = parts[place].next) tokens.push_back(parts[place].token);
}

void Tokenizer::add_text(std::string_view text, std::vector<TokenId>& tokens) const {
  for (const std::string_view piece : split_text(text)) add_piece(piece, tokens);
}

std::vector<TokenId> Tokenizer::encode(std::string_view text) const {
  std::vector<TokenId> tokens;
  add_text(text, tokens);
  return tokens;
}

std::vector<TokenId> Tokenizer::encode_with_special_tokens(std::string_view text) const {
  std::vector<TokenId> tokens;
  std::size_t position = 0;
  while (position <= text.size()) {
    const auto special = std::ranges::find_if(special_tokens_, [&](const SpecialToken& candidate) {
      return text.substr(position).starts_with(candidate.text);
    });
    if (special == special_tokens_.end() && position < text.size()) {
      ++position;
      continue;
    }
    add_text(text.substr(0, position), tokens);
    if (special == special_tokens_.end()) break;
    tokens.push_back(special->token);
    text.remove_prefix(position + special->text.size());
    position = 0;
  }
  return tokens;
}

std::string Tokenizer::decode(std::span<const TokenId> tokens) const {
  std::string text;
  for (const TokenId token : tokens) {
    if (!is_special(token)) text += bytes_of(token);
  }
  return text;
}

}  // namespace homefire
