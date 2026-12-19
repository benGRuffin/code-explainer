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

# The web server is the only part that needs the large httplib header.
find_package(Threads REQUIRED)
add_library(explainer_server STATIC src/server.cpp)
target_link_libraries(explainer_server PUBLIC explainer_core Threads::Threads)
target_include_directories(explainer_server SYSTEM PUBLIC third_party/httplib)
if(WIN32)
    target_compile_definitions(explainer_server PUBLIC _WIN32_WINNT=0x0A00)
    target_link_libraries(explainer_server PUBLIC ws2_32 crypt32)
endif()

# The app. Run this in CLion, then open the address that it prints.
add_executable(code_explainer src/main.cpp)
target_link_libraries(code_explainer PRIVATE explainer_server)
target_compile_definitions(code_explainer PRIVATE PROJECT_DIR="${CMAKE_SOURCE_DIR}")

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
    tests/test_server.cpp
)
target_link_libraries(all_tests PRIVATE explainer_server)
# Where the tests find tests/samples.
target_compile_definitions(all_tests PRIVATE PROJECT_DIR="${CMAKE_SOURCE_DIR}")

if(MINGW)
    # httplib is so large that its unoptimized debug information overflows a limit
    # in MinGW's linker ("relocation truncated to fit"). -Og makes it small enough
    # and is still meant for debugging.
    set_source_files_properties(src/server.cpp tests/test_server.cpp PROPERTIES
        COMPILE_OPTIONS "$<$<CONFIG:Debug>:-Og>")
endif()

add_test(NAME all_tests COMMAND all_tests)
