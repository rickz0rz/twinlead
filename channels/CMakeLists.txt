# The client library for Channels DVR, Plex and HDHomeRun guide data. It does not use Borealis, so it can build and test alone:
#   cmake -S channels -B build-tests -DCHANNELS_BUILD_TESTS=ON
#   cmake --build build-tests && ctest --test-dir build-tests

cmake_minimum_required(VERSION 3.18)
project(channels CXX)

option(CHANNELS_BUILD_TESTS "Build the tests of the channels library" OFF)

# The library uses the copy of nlohmann/json that Borealis has.
set(CHANNELS_JSON_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../library/borealis/library/include/borealis/extern"
    CACHE PATH "The folder that contains nlohmann/json.hpp")

find_package(CURL REQUIRED)

add_library(channels STATIC
    src/client.cpp
    src/curl_transport.cpp
    src/discovery.cpp
    src/guide_filter.cpp
    src/parse.cpp
    src/plex.cpp
    src/psip.cpp
)
target_compile_features(channels PUBLIC cxx_std_17)
target_include_directories(channels PUBLIC include PRIVATE ${CHANNELS_JSON_INCLUDE})
target_link_libraries(channels PUBLIC CURL::libcurl)

if (CHANNELS_BUILD_TESTS)
    include(FetchContent)
    FetchContent_Declare(doctest
        URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.11.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    # doctest 2.4.11 asks for an old CMake version, which CMake 4 refuses without this setting.
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
    FetchContent_MakeAvailable(doctest)

    add_executable(channels_tests tests/client_tests.cpp tests/discovery_tests.cpp tests/guide_filter_tests.cpp
        tests/parse_tests.cpp tests/plex_tests.cpp tests/psip_tests.cpp)
    target_link_libraries(channels_tests PRIVATE channels doctest::doctest_with_main)
    target_include_directories(channels_tests PRIVATE ${CHANNELS_JSON_INCLUDE})
    target_compile_definitions(channels_tests PRIVATE
        CHANNELS_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../tests/fixtures")

    add_executable(channels_probe tests/probe.cpp)
    target_link_libraries(channels_probe PRIVATE channels)

    enable_testing()
    add_test(NAME channels_tests COMMAND channels_tests)
endif ()
