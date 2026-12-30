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
FetchContent_Declare(cli11
  URL https://github.com/CLIUtils/CLI11/archive/refs/tags/v2.7.2.tar.gz
  URL_HASH SHA256=46eef3101da70852ec7af026e09d485ccee81813331c8c6052d39344443b83da
  SYSTEM)
# Only plain HTTP on this computer is needed, so it shouldn't pick up extra libraries it happens to find.
foreach(extra OPENSSL ZLIB BROTLI ZSTD)
  set(HTTPLIB_USE_${extra}_IF_AVAILABLE OFF)
endforeach()
set(HTTPLIB_INSTALL OFF)
FetchContent_Declare(httplib
  URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.72.0.tar.gz
  URL_HASH SHA256=9de44ef21c61ed0ab09d2f3d3ee31fb3d51b7c2926c6da4623f409df8ba2f510
  SYSTEM)
FetchContent_MakeAvailable(json cli11 httplib)
if(HOMEFIRE_BUILD_TESTS)
  set(BUILD_GMOCK OFF)
  set(INSTALL_GTEST OFF)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/releases/download/v1.18.0/googletest-1.18.0.tar.gz
    URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
    SYSTEM)
  FetchContent_MakeAvailable(googletest)
endif()

# Part of macOS. Linux systems have it as a package, such as libcurl4-openssl-dev.
find_package(CURL 7.85 REQUIRED)
find_package(Threads REQUIRED)

if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Everything except main() lives in a library, so tests link the same code the program runs.
add_library(homefire_engine STATIC
  src/core/config.cpp
  src/core/files.cpp
  src/core/memory.cpp
  src/core/paths.cpp
  src/core/sha256.cpp
  src/core/tensor.cpp
  src/core/utf8.cpp
  src/core/version.cpp
  src/core/workers.cpp
  src/cpu/avx2.cpp
  src/cpu/instructions.cpp
  src/cpu/math.cpp
  src/cpu/neon.cpp
  src/cpu/weights.cpp
  src/gpu/choice.cpp
  src/kv/cache.cpp
  src/loader/catalog.cpp
  src/loader/download.cpp
  src/loader/downloader.cpp
  src/loader/mapped_file.cpp
  src/loader/model_files.cpp
  src/loader/safetensors.cpp
  src/model/forward.cpp
  src/model/loaded_model.cpp
  src/model/model.cpp
  src/model/rotary.cpp
  src/sampling/sampler.cpp
  src/sched/engine.cpp
  src/sched/generation.cpp
  src/sched/step_log.cpp
  src/server/chat_request.cpp
  src/server/chat_store.cpp
  src/server/chats.cpp
  src/server/completions.cpp
  src/server/dashboard.cpp
  src/server/http.cpp
  src/server/models.cpp
  src/server/request.cpp
  src/server/server.cpp
  src/tokenizer/character_ranges.cpp
  src/tokenizer/chat.cpp
  src/tokenizer/split.cpp
  src/tokenizer/text_stream.cpp
  src/tokenizer/tokenizer.cpp)
target_include_directories(homefire_engine PUBLIC include)
target_link_libraries(homefire_engine
  PUBLIC Threads::Threads
  PRIVATE CURL::libcurl httplib::httplib nlohmann_json::nlohmann_json)

# The graphics chip of a Mac. Its programs are part of ours as text, and Metal translates them when the engine starts.
if(APPLE)
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 20)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/gpu/kernels.metal)
  file(READ src/gpu/kernels.metal HOMEFIRE_KERNELS)
  configure_file(src/gpu/kernels.h.in gpu/kernels.h @ONLY)
  target_sources(homefire_engine PRIVATE src/gpu/gpu.mm src/gpu/runner.cpp)
  set_source_files_properties(src/gpu/gpu.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_include_directories(homefire_engine PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/gpu)
  target_link_libraries(homefire_engine PRIVATE "-framework Metal" "-framework Foundation")
else()
  target_sources(homefire_engine PRIVATE src/gpu/none.cpp)
endif()

# Only this one file, so that the program still runs on processors without these instructions.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64" AND NOT MSVC)
  set_source_files_properties(src/cpu/avx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
endif()

# Set on this one file so that a new version number doesn't rebuild the whole engine.
set_source_files_properties(src/core/version.cpp PROPERTIES
  COMPILE_DEFINITIONS "HOMEFIRE_VERSION=\"${PROJECT_VERSION}\"")

add_executable(homefire
  src/cli/chat_command.cpp
  src/cli/compare_command.cpp
  src/cli/computing_options.cpp
  src/cli/download_command.cpp
  src/cli/main.cpp
  src/cli/measure_command.cpp
  src/cli/serve_command.cpp
  src/cli/tokens_command.cpp)
target_link_libraries(homefire PRIVATE homefire_engine CLI11::CLI11 nlohmann_json::nlohmann_json)

if(HOMEFIRE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
