#include "server/http.h"

#include <format>

namespace homefire {

std::string to_text(const Reply& data) { return data.dump(-1, ' ', false, Reply::error_handler_t::replace); }

Reply error_content(int status, std::string_view code, std::string_view message) {
  const bool can_be_repeated = status == 429 || status >= 500;
  return {{"error",
           {{"type", can_be_repeated ? "server_error" : "invalid_request_error"},
            {"code", code},
            {"message", message}}}};
}

void reply(httplib::Response& response, int status, const Reply& content) {
  response.status = status;
  response.set_content(to_text(content), "application/json");
}

void reply(httplib::Response& response, const RequestError& error) {
  reply(response, error.status, error_content(error.status, error.code, error.what()));
}

nlohmann::json read_body(const httplib::Request& request) {
  if (!request.get_header_value("Content-Type").starts_with("application/json")) {
    throw RequestError(415, "not_json", "The Content-Type header has to be application/json.");
  }
  return read_object(request.body);
}

bool send_event(httplib::DataSink& sink, std::string_view data) {
  const std::string event = std::format("data: {}\n\n", data);
  return sink.write(event.data(), event.size());
}

}  // namespace homefire
