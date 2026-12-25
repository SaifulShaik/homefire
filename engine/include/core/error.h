#pragma once

#include <stdexcept>

namespace homefire {

// A problem the person using Homefire can understand and act on. They are shown the message as it is.
class Error : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

}  // namespace homefire
