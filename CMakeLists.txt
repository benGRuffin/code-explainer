cmake_minimum_required(VERSION 3.25)
project(code_explainer CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
    add_compile_options(/W4 /utf-8)
else()
    add_compile_options(-Wall -Wextra -pedantic)
endif()

if(MINGW)
    # Link everything in, so the programs also run outside CLion, where the
    # compiler's DLLs are not on the path. GCC 13 defines one small library
    # function twice in C++23 static builds, so the linker must accept that.
    add_link_options(-static -Wl,--allow-multiple-definition)
endif()

# Everything except the web server, so the tests can use it without a network.
add_library(explainer_core STATIC
    src/lexer.cpp
    src/parser.cpp
    src/cfg.cpp
    src/analysis.cpp
    src/mermaid.cpp
    src/settings.cpp
    src/claude_client.cpp
    src/curl_post.cpp
    src/explain.cpp
    src/api.cpp
    src/text.cpp
)
target_include_directories(explainer_core PUBLIC src)
# SYSTEM hides warnings from third-party code.
target_include_directories(explainer_core SYSTEM PUBLIC third_party)

# Developer tool: prints the statement tree, so it can be compared with Python's.
add_executable(dump_tree tools/dump_tree.cpp)
target_link_libraries(dump_tree PRIVATE explainer_core)

# All tests. Run the "all_tests" configuration in CLion, or use ctest.
enable_testing()
add_executable(all_tests
    tests/test_main.cpp
    tests/test_parser.cpp
    tests/test_cfg.cpp
    tests/test_analysis.cpp
    tests/test_explain.cpp
    tests/test_api.cpp
)
target_link_libraries(all_tests PRIVATE explainer_core)
# Where the tests find tests/samples.
target_compile_definitions(all_tests PRIVATE PROJECT_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME all_tests COMMAND all_tests)
