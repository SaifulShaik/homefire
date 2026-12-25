cmake_minimum_required(VERSION 3.25)
project(homefire VERSION 0.1.0 LANGUAGES CXX)

option(HOMEFIRE_BUILD_TESTS "Build the tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# An unoptimised engine is many times slower, so nobody should build one by accident.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Libraries come before the warning flags below, so those flags only judge our own code.
include(FetchContent)
FetchContent_Declare(json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  SYSTEM)
FetchContent_MakeAvailable(json)
if(HOMEFIRE_BUILD_TESTS)
  set(BUILD_GMOCK OFF)
  set(INSTALL_GTEST OFF)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/releases/download/v1.18.0/googletest-1.18.0.tar.gz
    URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
    SYSTEM)
  FetchContent_MakeAvailable(googletest)
endif()

if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Everything except main() lives in a library, so tests link the same code the program runs.
add_library(homefire_engine STATIC
  src/core/config.cpp
  src/core/tensor.cpp
  src/core/version.cpp
  src/loader/mapped_file.cpp
  src/loader/model_files.cpp
  src/loader/safetensors.cpp)
target_include_directories(homefire_engine PUBLIC include)
target_link_libraries(homefire_engine PRIVATE nlohmann_json::nlohmann_json)

# Set on this one file so that a new version number doesn't rebuild the whole engine.
set_source_files_properties(src/core/version.cpp PROPERTIES
  COMPILE_DEFINITIONS "HOMEFIRE_VERSION=\"${PROJECT_VERSION}\"")

add_executable(homefire src/cli/main.cpp)
target_link_libraries(homefire PRIVATE homefire_engine)

if(HOMEFIRE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
