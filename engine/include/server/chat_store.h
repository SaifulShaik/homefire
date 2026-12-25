#pragma once

#include <nlohmann/json.hpp>

#include <filesystem>
#include <mutex>
#include <string>

namespace homefire {

// The saved chats, one file for each. docs/api.md shows what is in them. Several threads can use this at
// the same time.
//
// Throws RequestError if a chat doesn't exist or a change makes no sense, and Error if the disk is the problem.
class ChatStore {
 public:
  // Keeps the order of the fields, which makes the files pleasant to read.
  using json = nlohmann::ordered_json;

  explicit ChatStore(std::filesystem::path folder);

  // All chats without their messages, the latest one first, and the ids of the files that are damaged.
  json list() const;

  // A chat with everything in it.
  json open(const std::string& id) const;

  // These two return the chat without its messages.
  json create(const nlohmann::json& content);
  json change(const std::string& id, const nlohmann::json& changes);

  void remove(const std::string& id);

 private:
  std::filesystem::path path_of(const std::string& id) const;
  json read(const std::filesystem::path& path) const;
  json save(json chat) const;

  const std::filesystem::path folder_;
  mutable std::mutex mutex_;
};

}  // namespace homefire
