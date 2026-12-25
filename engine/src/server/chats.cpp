#include "server/endpoints.h"

namespace homefire {

void add_chats(httplib::Server& server, ChatStore& chats) {
  server.Get("/api/chats", [&](const httplib::Request&, httplib::Response& response) {
    reply(response, 200, chats.list());
  });
  server.Post("/api/chats", [&](const httplib::Request& request, httplib::Response& response) {
    reply(response, 201, chats.create(read_body(request)));
  });
  server.Get("/api/chats/:id", [&](const httplib::Request& request, httplib::Response& response) {
    reply(response, 200, chats.open(request.path_params.at("id")));
  });
  server.Patch("/api/chats/:id", [&](const httplib::Request& request, httplib::Response& response) {
    reply(response, 200, chats.change(request.path_params.at("id"), read_body(request)));
  });
  server.Delete("/api/chats/:id", [&](const httplib::Request& request, httplib::Response& response) {
    chats.remove(request.path_params.at("id"));
    response.status = 204;
  });
}

}  // namespace homefire
