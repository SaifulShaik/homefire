#include "core/memory.h"
#include "core/paths.h"
#include "server/endpoints.h"

#include <algorithm>
#include <string>
#include <vector>

namespace homefire {
namespace {

Reply describe(const KnownModel& model, const EngineStatus& engine, const Downloader& downloader) {
  const bool downloading = downloader.running() == model.name;
  Reply result = {{"name", model.name},
                  {"status", downloading ? "downloading" : is_installed(model) ? "installed" : "not_installed"},
                  {"loaded", engine.state == EngineStatus::State::ready && engine.model == model.name},
                  {"download_bytes", model.size()},
                  {"downloaded_bytes", downloaded_size(model, models_folder() / model.name)},
                  {"memory_bytes", model.memory(cpu::usual_precision())},
                  {"fits", fits_in_memory(model.memory(cpu::usual_precision()))}};
  if (const std::string problem = downloader.problem(model.name); !problem.empty()) result["message"] = problem;
  return result;
}

// The list in the OpenAI format, with only the models that are on this computer.
Reply installed(const EngineStatus& status) {
  const std::string in_use = status.state == EngineStatus::State::ready ? status.model : "";
  std::vector<std::string> names = installed_models();
  // A model can also be loaded from a folder of its own.
  if (!in_use.empty() && std::ranges::find(names, in_use) == names.end()) names.push_back(in_use);
  Reply list = Reply::array();
  for (const std::string& name : names) list.push_back({{"id", name}, {"object", "model"}, {"loaded", name == in_use}});
  return {{"object", "list"}, {"data", list}};
}

const KnownModel& find(std::string_view name) {
  try {
    return find_known_model(name);
  } catch (const Error& error) {
    throw RequestError(404, "not_found", error.what());
  }
}

// The model that the body of a request names.
const KnownModel& model_in(const httplib::Request& request) {
  const auto body = read_body(request);
  if (body.size() != 1 || !body.contains("model")) refuse("The request has to have the field \"model\", and nothing else.");
  return find(read_text("model", body["model"], 1000));
}

}  // namespace

void add_models(httplib::Server& server, Engine& engine, Downloader& downloader) {
  server.Get("/v1/models", [&](const httplib::Request&, httplib::Response& response) {
    reply(response, 200, installed(engine.status()));
  });
  server.Get("/api/models", [&](const httplib::Request&, httplib::Response& response) {
    Reply list = Reply::array();
    for (const KnownModel& model : known_models()) list.push_back(describe(model, engine.status(), downloader));
    reply(response, 200, {{"models", list}, {"computer_memory_bytes", computer_memory()}});
  });
  server.Post("/api/models/download", [&](const httplib::Request& request, httplib::Response& response) {
    const KnownModel& model = model_in(request);
    if (!is_installed(model) && !downloader.start(model)) {
      throw RequestError(409, "already_downloading", "Another model is being downloaded. Wait until it is done, or stop it first.");
    }
    reply(response, 202, describe(model, engine.status(), downloader));
  });
  server.Delete("/api/models/download", [&](const httplib::Request&, httplib::Response& response) {
    downloader.stop();
    response.status = 204;
  });
  server.Post("/api/models/load", [&](const httplib::Request& request, httplib::Response& response) {
    const KnownModel& model = model_in(request);
    if (!is_installed(model)) throw RequestError(404, "not_installed", "This model has to be downloaded first.");
    engine.load(std::string(model.name), models_folder() / model.name);
    reply(response, 202, health(engine.status()));
  });
  server.Delete("/api/models/:name", [&](const httplib::Request& request, httplib::Response& response) {
    const KnownModel& model = find(request.path_params.at("name"));
    if (downloader.running() == model.name) downloader.stop();
    if (engine.status().model == model.name) engine.unload();
    delete_model(model, models_folder() / model.name);
    response.status = 204;
  });
}

}  // namespace homefire
