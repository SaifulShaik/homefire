#pragma once

#include "server/request.h"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <string>
#include <string_view>

namespace homefire {

// For everything that is sent. It keeps the order of the fields, so that they come as docs/api.md shows them.
using Reply = nlohmann::ordered_json;

// Names and messages can contain anything. What isn't valid text is replaced, because an exception in the
// middle of a stream would end the whole program.
std::string to_text(const Reply& data);

Reply error_content(int status, std::string_view code, std::string_view message);

void reply(httplib::Response& response, int status, const Reply& content);
void reply(httplib::Response& response, const RequestError& error);

// The body of a request, which has to be a JSON object and has to say so. No website can send that without
// the browser asking us first.
nlohmann::json read_body(const httplib::Request& request);

// Sends one server-sent event. Returns false if nobody is listening any more.
bool send_event(httplib::DataSink& sink, std::string_view data);

}  // namespace homefire
