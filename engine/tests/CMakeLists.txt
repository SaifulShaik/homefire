add_test(NAME prints_version COMMAND homefire --version)
set_tests_properties(prints_version PROPERTIES
  PASS_REGULAR_EXPRESSION "^homefire ${PROJECT_VERSION}\n$")
add_test(NAME refuses_unknown_option COMMAND homefire --nonsense)
set_tests_properties(refuses_unknown_option PROPERTIES WILL_FAIL TRUE)
add_test(NAME lists_models_for_an_unknown_name COMMAND homefire download no-such-model)
set_tests_properties(lists_models_for_an_unknown_name PROPERTIES
  PASS_REGULAR_EXPRESSION "no model called \"no-such-model\".*SmolLM2-1.7B-Instruct")
add_test(NAME shows_tokens COMMAND homefire tokens --model ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-grouped-tied "is 42")
set_tests_properties(shows_tokens PROPERTIES PASS_REGULAR_EXPRESSION "\"4\"\n +[0-9]+  \"2\"\n[0-9]+ tokens")
add_test(NAME says_how_to_get_a_missing_model COMMAND homefire tokens --model SmolLM2-135M-Instruct "Hi")
set_tests_properties(says_how_to_get_a_missing_model PROPERTIES
  ENVIRONMENT "HOME=/no/such/home;XDG_DATA_HOME=" PASS_REGULAR_EXPRESSION "homefire download SmolLM2-135M-Instruct")

add_test(NAME answers_a_question COMMAND homefire chat --device cpu --model ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-grouped-tied
  --max-tokens 5 --seed 1 "is 42")
set_tests_properties(answers_a_question PROPERTIES PASS_REGULAR_EXPRESSION "cut off at its limit.*\n5 tokens at .*--seed 1 gives")
add_test(NAME explains_a_wrong_option COMMAND homefire chat --device cpu --model ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-grouped-tied
  --temperature 5 "is 42")
set_tests_properties(explains_a_wrong_option PROPERTIES PASS_REGULAR_EXPRESSION "homefire: The temperature must be between 0 and 2")

add_test(NAME measures_speed COMMAND homefire measure --device cpu --model ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-grouped-tied
  --read 40 --write 4 --rounds 2 --threads 2)
set_tests_properties(measures_speed PROPERTIES PASS_REGULAR_EXPRESSION "Reading +[0-9.]+ tokens per second.*Writing +[0-9.]+ tokens.*Multiplying with the weights +[0-9.]+%")
add_test(NAME measures_speed_with_plain_instructions COMMAND homefire measure --device cpu
  --model ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-grouped-tied --read 40 --write 4 --rounds 2 --threads 2 --instructions plain)
set_tests_properties(measures_speed_with_plain_instructions PROPERTIES PASS_REGULAR_EXPRESSION "With 2 threads, plain instructions")
add_test(NAME refuses_unknown_instructions COMMAND homefire measure --device cpu
  --model ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-grouped-tied --instructions mmx)
set_tests_properties(refuses_unknown_instructions PROPERTIES PASS_REGULAR_EXPRESSION "instructions: mmx not in {.*plain}")
add_test(NAME measures_speed_with_four_bits COMMAND homefire measure --device cpu
  --model ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-grouped-tied --read 40 --write 4 --rounds 2 --bits 4)
set_tests_properties(measures_speed_with_four_bits PROPERTIES PASS_REGULAR_EXPRESSION "instructions, 4 bits")
add_test(NAME refuses_other_bits COMMAND homefire measure --device cpu --model ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-grouped-tied --bits 5)
set_tests_properties(refuses_other_bits PROPERTIES PASS_REGULAR_EXPRESSION "bits: 5 not in {.*8.*}")
add_test(NAME compares_fewer_bits COMMAND homefire compare --model ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-grouped-tied
  --text ${PROJECT_SOURCE_DIR}/../LICENSE --tokens 300)
set_tests_properties(compares_fewer_bits PROPERTIES
  PASS_REGULAR_EXPRESSION "32 bits: .*100.0% of.* 8 bits: .* 4 bits: ")
if(APPLE)
  add_test(NAME measures_speed_on_the_graphics_chip COMMAND homefire measure --device gpu
    --model ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-grouped-tied --read 40 --write 4 --rounds 2)
  set_tests_properties(measures_speed_on_the_graphics_chip PROPERTIES
    PASS_REGULAR_EXPRESSION "On the graphics chip .*Reading +[0-9.]+ tokens per second.*Writing +[0-9.]+ tokens")
endif()
add_test(NAME refuses_no_threads_at_all COMMAND homefire measure --device cpu --model ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-grouped-tied --threads 0)
set_tests_properties(refuses_no_threads_at_all PROPERTIES WILL_FAIL TRUE)

add_executable(homefire_tests
  chats_test.cpp
  config_test.cpp
  dashboard_test.cpp
  download_test.cpp
  files_test.cpp
  forward_test.cpp
  generation_test.cpp
  instructions_test.cpp
  math_test.cpp
  model_files_test.cpp
  models_api_test.cpp
  reference_test.cpp
  safetensors_test.cpp
  sampler_test.cpp
  server_test.cpp
  sha256_test.cpp
  step_log_test.cpp
  tensor_test.cpp
  text_stream_test.cpp
  together_test.cpp
  tokenizer_test.cpp
  weights_test.cpp
  workers_test.cpp
  support/device.cpp
  support/reference.cpp)
if(APPLE)
  target_sources(homefire_tests PRIVATE gpu_test.cpp)
endif()
target_include_directories(homefire_tests PRIVATE .)
target_link_libraries(homefire_tests PRIVATE
  homefire_engine nlohmann_json::nlohmann_json httplib::httplib GTest::gtest_main)
target_compile_definitions(homefire_tests PRIVATE
  HOMEFIRE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
  HOMEFIRE_MODELS="${PROJECT_SOURCE_DIR}/../models")

include(GoogleTest)
gtest_discover_tests(homefire_tests PROPERTIES TIMEOUT 300)
if(APPLE)
  # Whatever runs a whole model has to work on the graphics chip too.
  gtest_discover_tests(homefire_tests TEST_LIST gpu_tests TEST_PREFIX "OnGpu." TEST_FILTER
    "*GreedyAnswer.IsTheSameAsPythons*:TinyGeneration.*:EngineWithManyAnswers.*:TinyServer.*:EndlessServer.*:DashboardTest*"
    PROPERTIES TIMEOUT 300 ENVIRONMENT HOMEFIRE_TEST_DEVICE=gpu)
endif()
