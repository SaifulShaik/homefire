#include "core/version.h"

#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
  if (argc > 1 && std::string_view(argv[1]) != "--version") {
    std::cerr << "homefire: unknown option '" << argv[1] << "'. Try: homefire --version\n";
    return 2;
  }
  std::cout << "homefire " << homefire::version() << '\n';
  return 0;
}
