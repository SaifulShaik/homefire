add_test(NAME prints_version COMMAND homefire --version)
set_tests_properties(prints_version PROPERTIES
  PASS_REGULAR_EXPRESSION "^homefire ${PROJECT_VERSION}\n$")
add_test(NAME refuses_unknown_option COMMAND homefire --nonsense)
set_tests_properties(refuses_unknown_option PROPERTIES WILL_FAIL TRUE)
add_test(NAME lists_models_for_an_unknown_name COMMAND homefire download no-such-model)
set_tests_properties(lists_models_for_an_unknown_name PROPERTIES
  PASS_REGULAR_EXPRESSION "no model called \"no-such-model\".*SmolLM2-1.7B-Instruct")

add_executable(homefire_tests
  config_test.cpp
  download_test.cpp
  model_files_test.cpp
  reference_test.cpp
  safetensors_test.cpp
  sha256_test.cpp
  tensor_test.cpp
  tokenizer_test.cpp
  support/reference.cpp)
target_include_directories(homefire_tests PRIVATE .)
target_link_libraries(homefire_tests PRIVATE
  homefire_engine nlohmann_json::nlohmann_json httplib::httplib GTest::gtest_main)
target_compile_definitions(homefire_tests PRIVATE
  HOMEFIRE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
  HOMEFIRE_MODELS="${PROJECT_SOURCE_DIR}/../models")

include(GoogleTest)
gtest_discover_tests(homefire_tests)
