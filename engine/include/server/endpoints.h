#pragma once

#include "loader/downloader.h"
#include "sched/engine.h"
#include "server/chat_store.h"
#include "server/http.h"

#include <atomic>

namespace homefire {

// Each of these adds one group of addresses to the server. docs/api.md describes them. Everything they are
// given has to outlive the server.

// `open_answers` counts the answers that somebody is waiting for.
void add_completions(httplib::Server& server, Engine& engine, std::atomic<int>& open_answers);
void add_models(httplib::Server& server, Engine& engine, Downloader& downloader);
void add_chats(httplib::Server& server, ChatStore& chats);
void add_dashboard(httplib::Server& server, Engine& engine);

// The content of /health.
Reply health(const EngineStatus& status);

}  // namespace homefire
