cmake_minimum_required(VERSION 3.24)
project(homefire VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# An unoptimised engine is many times slower, so nobody should build one by accident.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Everything except main() lives in a library, so tests link the same code the program runs.
add_library(homefire_engine STATIC src/core/version.cpp)
target_include_directories(homefire_engine PUBLIC include)

# Set on this one file so that a new version number doesn't rebuild the whole engine.
set_source_files_properties(src/core/version.cpp PROPERTIES
  COMPILE_DEFINITIONS "HOMEFIRE_VERSION=\"${PROJECT_VERSION}\"")

add_executable(homefire src/cli/main.cpp)
target_link_libraries(homefire PRIVATE homefire_engine)

enable_testing()
add_test(NAME prints_version COMMAND homefire --version)
set_tests_properties(prints_version PROPERTIES
  PASS_REGULAR_EXPRESSION "^homefire ${PROJECT_VERSION}\n$")
add_test(NAME refuses_unknown_option COMMAND homefire --nonsense)
set_tests_properties(refuses_unknown_option PROPERTIES WILL_FAIL TRUE)
