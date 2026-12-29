# The core library of twinlead: the shared HTTP layer, the models and the theme files. It also has
# the clients for Channels DVR, Jellyfin, Plex and the ATSC guide data of HDHomeRun tuners. It does
# not use Borealis, so it can build and test alone:
#   cmake -S core -B build-tests -DTWINLEAD_BUILD_TESTS=ON
#   cmake --build build-tests && ctest --test-dir build-tests

cmake_minimum_required(VERSION 3.18)
project(twinlead_core CXX)

option(TWINLEAD_BUILD_TESTS "Build the tests of the core library" OFF)

# The library uses the copy of nlohmann/json that Borealis has.
set(TWINLEAD_JSON_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../library/borealis/library/include/borealis/extern"
    CACHE PATH "The folder that contains nlohmann/json.hpp")

find_package(CURL REQUIRED)

add_library(twinlead_core STATIC
    src/backend.cpp
    src/curl_transport.cpp
    src/guide_filter.cpp
    src/http.cpp
    src/models.cpp
    src/live_connection.cpp
    src/live_updates.cpp
    src/saved_servers.cpp
    src/schedule.cpp
    src/search.cpp
    src/channel_entry.cpp
    src/live_timeline.cpp
    src/text_format.cpp
    src/channelsdvr/backend.cpp
    src/channelsdvr/client.cpp
    src/channelsdvr/discovery.cpp
    src/channelsdvr/parse.cpp
    src/hdhomerun/psip.cpp
    src/jellyfin/backend.cpp
    src/jellyfin/client.cpp
    src/jellyfin/discovery.cpp
    src/plex/backend.cpp
    src/plex/client.cpp
    src/theme.cpp
)
target_compile_features(twinlead_core PUBLIC cxx_std_17)
target_include_directories(twinlead_core PUBLIC include PRIVATE ${TWINLEAD_JSON_INCLUDE})
target_link_libraries(twinlead_core PUBLIC CURL::libcurl)

if (TWINLEAD_BUILD_TESTS)
    include(FetchContent)
    FetchContent_Declare(doctest
        URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.11.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    # doctest 2.4.11 asks for an old CMake version, which CMake 4 refuses without this setting.
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
    FetchContent_MakeAvailable(doctest)

    add_executable(twinlead_tests tests/client_tests.cpp tests/discovery_tests.cpp tests/guide_filter_tests.cpp
        tests/jellyfin_tests.cpp tests/parse_tests.cpp tests/plex_tests.cpp tests/psip_tests.cpp
        tests/live_updates_tests.cpp tests/saved_servers_tests.cpp tests/search_tests.cpp tests/text_format_tests.cpp tests/theme_tests.cpp
        tests/channel_entry_tests.cpp tests/schedule_tests.cpp
        tests/live_timeline_tests.cpp tests/watch_progress_tests.cpp tests/playback_retry_tests.cpp)
    target_link_libraries(twinlead_tests PRIVATE twinlead_core doctest::doctest_with_main)
    target_include_directories(twinlead_tests PRIVATE ${TWINLEAD_JSON_INCLUDE})
    # The theme tests read the built-in theme files.
    target_compile_definitions(twinlead_tests PRIVATE
        TWINLEAD_THEMES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../resources/themes")
    target_compile_definitions(twinlead_tests PRIVATE
        TWINLEAD_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../tests/fixtures")

    add_executable(twinlead_probe tests/probe.cpp)
    target_link_libraries(twinlead_probe PRIVATE twinlead_core)

    enable_testing()
    add_test(NAME twinlead_tests COMMAND twinlead_tests)
endif ()
