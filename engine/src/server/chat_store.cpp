#include "server/chat_store.h"

#include "core/files.h"
#include "server/request.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <random>
#include <string_view>
#include <vector>

namespace homefire {
namespace {

namespace fs = std::filesystem;
using json = ChatStore::json;

constexpr std::size_t longest_title = 200;
constexpr std::size_t id_length = 16;

bool is_id(std::string_view text) {
  return text.size() == id_length && text.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

std::string new_id() {
  std::random_device random;
  return std::format("{:08x}{:08x}", random(), random());
}

// Seconds since the start of 1970, down to the millisecond.
double now() {
  const auto time = std::chrono::system_clock::now().time_since_epoch();
  return static_cast<double>(std::chrono::duration_cast<std::chrono::milliseconds>(time).count()) / 1000;
}

// An answer can carry what the app shows below it.
void check_answer_field(const std::string& role, const std::string& name, const nlohmann::json& value) {
  if (role == "assistant") {
    if (name == "model") return void(read_text(name, value, 1000));
    if (name == "completion_tokens" || name == "dropped_messages") return void(read_whole_number(name, value));
    if (name == "first_token_seconds" || name == "tokens_per_second") return void(read_number(name, value));
    if (name == "finish_reason") {
      const std::string& reason = read_text(name, value, 100);
      if (reason == "stop" || reason == "length" || reason == "cancelled" || reason == "failed") return;
      refuse("\"finish_reason\" has to be \"stop\", \"length\", \"cancelled\" or \"failed\".");
    }
  }
  refuse(std::format("A message with the role \"{}\" has no field \"{}\".", role, name.substr(0, 100)));
}

// Puts the new title and messages into a chat, after checking them.
void apply(const nlohmann::json& changes, json& chat) {
  for (const auto& [name, value] : changes.items()) {
    if (name == "title") {
      chat["title"] = read_text(name, value, longest_title);
      if (chat["title"].get_ref<const std::string&>().empty()) refuse("\"title\" can't be empty.");
    } else if (name == "messages") {
      check_messages(value, check_answer_field);
      chat["messages"] = value;
      chat["updated"] = now();
    } else {
      refuse(std::format("There is no field \"{}\".", name.substr(0, 100)));
    }
  }
}

json without_messages(json chat) {
  chat.erase("messages");
  return chat;
}

}  // namespace

ChatStore::ChatStore(fs::path folder) : folder_(std::move(folder)) {
  // A crash in the middle of saving leaves a temporary file behind, with the text of a chat that the user may
  // have deleted since. Only old ones are removed, in case Homefire runs twice and is saving right now.
  const auto a_minute_ago = fs::file_time_type::clock::now() - std::chrono::minutes(1);
  std::error_code problem;
  std::vector<fs::path> leftovers;
  for (const auto& entry : fs::directory_iterator(folder_, problem)) {
    const std::string name = entry.path().filename().string();
    if (!is_id(name.substr(0, id_length)) || !name.ends_with(".tmp")) continue;
    const auto saved = entry.last_write_time(problem);
    if (!problem && saved < a_minute_ago) leftovers.push_back(entry.path());
  }
  for (const fs::path& leftover : leftovers) fs::remove(leftover, problem);
}

fs::path ChatStore::path_of(const std::string& id) const {
  // An id becomes a part of a path, so nothing but an id gets through here.
  if (is_id(id) && fs::exists(folder_ / (id + ".json"))) return folder_ / (id + ".json");
  throw RequestError(404, "not_found", "There is no such chat. Maybe it was deleted in another window.");
}

json ChatStore::read(const fs::path& path) const {
  json chat = json::parse(read_file(path), nullptr, false);
  const auto has = [&](const char* name, auto is_right) { return chat.contains(name) && (chat[name].*is_right)(); };
  if (!chat.is_object() || chat.value("id", json()) != path.stem().string() || !has("title", &json::is_string) ||
      !has("created", &json::is_number) || !has("updated", &json::is_number) || !has("messages", &json::is_array)) {
    throw Error(std::format("The file of this chat is damaged: {}", path.string()));
  }
  return chat;
}

json ChatStore::save(json chat) const {
  std::error_code problem;
  if (fs::create_directories(folder_, problem)) fs::permissions(folder_, fs::perms::owner_all, problem);
  write_safely(folder_ / (chat["id"].get<std::string>() + ".json"), chat.dump(2, ' ', false, json::error_handler_t::replace) + "\n");
  return without_messages(std::move(chat));
}

json ChatStore::list() const {
  const std::lock_guard lock(mutex_);
  std::vector<json> chats;
  json unreadable = json::array();
  std::error_code no_folder_yet;
  for (const auto& entry : fs::directory_iterator(folder_, no_folder_yet)) {
    const std::string id = entry.path().stem().string();
    if (entry.path().extension() != ".json" || !is_id(id)) continue;
    try {
      chats.push_back(without_messages(read(entry.path())));
    } catch (const Error&) {
      unreadable.push_back(id);
    }
  }
  std::ranges::sort(chats, [](const json& a, const json& b) { return a["updated"] > b["updated"]; });
  return {{"chats", chats}, {"unreadable", unreadable}};
}

json ChatStore::open(const std::string& id) const {
  const std::lock_guard lock(mutex_);
  return read(path_of(id));
}

json ChatStore::create(const nlohmann::json& content) {
  const double time = now();
  json chat = {{"id", new_id()}, {"title", "New chat"}, {"created", time}, {"updated", time}, {"messages", json::array()}};
  apply(content, chat);
  chat["updated"] = time;
  const std::lock_guard lock(mutex_);
  return save(std::move(chat));
}

json ChatStore::change(const std::string& id, const nlohmann::json& changes) {
  const std::lock_guard lock(mutex_);
  json chat = read(path_of(id));
  apply(changes, chat);
  return save(std::move(chat));
}

void ChatStore::remove(const std::string& id) {
  const std::lock_guard lock(mutex_);
  fs::remove(path_of(id));
}

}  // namespace homefire
