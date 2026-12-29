# twinlead: an unofficial client for Channels DVR, for the Nintendo Switch, the Steam Deck and Linux.
#
# Desktop:  cmake -B build -DPLATFORM_DESKTOP=ON && cmake --build build
# Switch:   cmake -B build_switch -DPLATFORM_SWITCH=ON && cmake --build build_switch --target twinlead.nro

cmake_minimum_required(VERSION 3.18)

set(BOREALIS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/library/borealis)
set(BOREALIS_LIBRARY ${BOREALIS_DIR}/library)

# Apply the patches in patches/borealis to the Borealis submodule. The step skips a patch that is
# already applied. A change of a patch makes CMake run this step again.
file(GLOB BOREALIS_PATCHES ${CMAKE_CURRENT_SOURCE_DIR}/patches/borealis/*.patch)
foreach(borealis_patch ${BOREALIS_PATCHES})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${borealis_patch})
    execute_process(COMMAND patch -p1 -R --dry-run -s -f -i ${borealis_patch}
        WORKING_DIRECTORY ${BOREALIS_DIR} RESULT_VARIABLE patch_applied OUTPUT_QUIET ERROR_QUIET)
    if(NOT patch_applied EQUAL 0)
        execute_process(COMMAND patch -p1 -N -s -i ${borealis_patch}
            WORKING_DIRECTORY ${BOREALIS_DIR} RESULT_VARIABLE patch_result)
        if(NOT patch_result EQUAL 0)
            message(FATAL_ERROR "Cannot apply ${borealis_patch} to Borealis")
        endif()
    endif()
endforeach()

# The platform options of Borealis: PLATFORM_DESKTOP, PLATFORM_SWITCH and others.
include(${BOREALIS_LIBRARY}/cmake/commonOption.cmake)

if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif ()

# Borealis selects its macOS frameworks from the deployment target, so it must have a value.
# APPLE is not set before project(), so use CMAKE_HOST_APPLE.
if (PLATFORM_DESKTOP AND CMAKE_HOST_APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version" FORCE)
endif ()

# The Borealis toolchain must come before project(). On the Switch, it loads the devkitPro toolchain.
include(${BOREALIS_LIBRARY}/cmake/toolchain.cmake)

project(twinlead C CXX)
set(VERSION_MAJOR "1")
set(VERSION_MINOR "6")
set(VERSION_ALTER "1")
set(PROJECT_AUTHOR "rickz0rz")
# The icon of the Switch menu, a 256x256 JPEG made from branding/twinlead-icon-1024.png.
set(PROJECT_ICON ${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.jpg)

# The Borealis toolchain removes the default flags of devkitPro. Without -mtp=soft, a thread_local
# variable uses tpidr_el0. That register is zero on the Switch, so the app stops with a data abort.
if (PLATFORM_SWITCH)
    add_compile_options(-mtp=soft -ftls-model=local-exec)
endif ()

# Borealis and the core library.
add_subdirectory(${BOREALIS_LIBRARY} borealis)
add_subdirectory(core)
if (PLATFORM_SWITCH)
    # The server search uses libnx on the Switch. Borealis sets __SWITCH__ only for its own targets.
    target_compile_definitions(twinlead_core PRIVATE __SWITCH__)
endif ()

# Yoga builds with -fno-rtti. Its objects then define their own copies of the typeinfo of
# std::exception, and the linker can select those copies. On macOS, libc++abi compares typeinfo
# by address, so "catch (const std::exception&)" then does not catch a std::runtime_error.
# Yoga does not use RTTI, so RTTI on has no other effect.
if (TARGET yogacore)
    target_compile_options(yogacore PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-frtti>)
endif ()

find_package(Threads REQUIRED)

# mpv plays the video. On the Switch, the static library needs the full dependency list
# from pkg-config. On desktop, the shared library is sufficient.
if (PLATFORM_SWITCH)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(MPV REQUIRED mpv)
    set(MPV_INCLUDE ${MPV_INCLUDE_DIRS})
    set(MPV_LINK ${MPV_STATIC_LDFLAGS})

    # The app links FFmpeg with the patches in patches/ffmpeg, in place of the FFmpeg of devkitPro.
    # scripts/build-switch-ffmpeg.sh builds it. The patches fix the captions of some channels.
    set(SWITCH_FFMPEG_DIR ${CMAKE_CURRENT_SOURCE_DIR}/build-deps/ffmpeg-switch CACHE PATH
        "The FFmpeg that scripts/build-switch-ffmpeg.sh builds")
    option(USE_STOCK_FFMPEG "Link the FFmpeg of devkitPro, without the patches of the app" OFF)
    if (NOT USE_STOCK_FFMPEG)
        if (NOT EXISTS ${SWITCH_FFMPEG_DIR}/lib/libavcodec.a)
            message(FATAL_ERROR "There is no patched FFmpeg in ${SWITCH_FFMPEG_DIR}. "
                "Run scripts/build-switch-ffmpeg.sh, or set -DUSE_STOCK_FFMPEG=ON.")
        endif ()
        set(MPV_LINK "")
        # Replace each FFmpeg library of the list with the file of the patched build. CMake expands
        # CMAKE_MATCH_1 before it evaluates a condition, so the file check is a separate if.
        foreach (item ${MPV_STATIC_LDFLAGS})
            set(patched "")
            if (item MATCHES "^-l(avcodec|avformat|avfilter|avutil|swresample|swscale|postproc)$")
                set(patched ${SWITCH_FFMPEG_DIR}/lib/lib${CMAKE_MATCH_1}.a)
            endif ()
            if (patched AND EXISTS ${patched})
                list(APPEND MPV_LINK ${patched})
            else ()
                list(APPEND MPV_LINK ${item})
            endif ()
        endforeach ()
        message(STATUS "FFmpeg: ${SWITCH_FFMPEG_DIR}")
    endif ()
else ()
    # scripts/build-desktop-deps.sh builds libmpv with the patched FFmpeg into build-deps/<os>-<arch>.
    # When that folder exists, the app uses it in place of the libmpv of the system.
    if (CMAKE_HOST_APPLE)
        set(DESKTOP_DEPS_OS macos)
    else ()
        set(DESKTOP_DEPS_OS linux)
    endif ()
    set(DESKTOP_DEPS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/build-deps/${DESKTOP_DEPS_OS}-${CMAKE_HOST_SYSTEM_PROCESSOR}
        CACHE PATH "The libraries that scripts/build-desktop-deps.sh builds")
    if (EXISTS ${DESKTOP_DEPS_DIR}/include/mpv/client.h)
        find_path(MPV_INCLUDE mpv/client.h PATHS ${DESKTOP_DEPS_DIR}/include NO_DEFAULT_PATH REQUIRED)
        find_library(MPV_LINK mpv PATHS ${DESKTOP_DEPS_DIR}/lib NO_DEFAULT_PATH REQUIRED)
        message(STATUS "libmpv: ${DESKTOP_DEPS_DIR}")
    else ()
        find_path(MPV_INCLUDE mpv/client.h REQUIRED)
        find_library(MPV_LINK mpv REQUIRED)
        message(WARNING "The app uses the libmpv of the system: ${MPV_LINK}. Its FFmpeg does not have "
            "the patches in patches/ffmpeg, so the captions of some channels show as broken text. "
            "Run scripts/build-desktop-deps.sh to build libmpv with the patched FFmpeg.")
    endif ()
endif ()

file(GLOB_RECURSE APP_SRC CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/app/src/*.cpp)
if (PLATFORM_SWITCH)
    # The libnx service start and stop functions that Borealis needs.
    list(APPEND APP_SRC ${BOREALIS_LIBRARY}/lib/platforms/switch/switch_wrapper.c)
endif ()

program_target(${PROJECT_NAME} "${APP_SRC}")
set_target_properties(${PROJECT_NAME} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(${PROJECT_NAME} PRIVATE app/include ${APP_PLATFORM_INCLUDE} ${MPV_INCLUDE})
target_compile_options(${PROJECT_NAME} PRIVATE ${APP_PLATFORM_OPTION})
target_link_libraries(${PROJECT_NAME} PRIVATE borealis twinlead_core ${MPV_LINK} ${CMAKE_THREAD_LIBS_INIT} ${APP_PLATFORM_LIB})
target_link_options(${PROJECT_NAME} PRIVATE ${APP_PLATFORM_LINK_OPTION})
if (PLATFORM_SWITCH)
    # See app/src/platform/switch_getaddrinfo.cpp.
    target_link_options(${PROJECT_NAME} PRIVATE -Wl,--wrap=getaddrinfo)
endif ()
target_compile_definitions(${PROJECT_NAME} PRIVATE
    APP_VERSION="${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_ALTER}")
# TWINLEAD_MAC_APP=ON builds the program of twinlead.app (packaging/macos/make-app.sh). It has no
# fonts of the Switch and shows the desktop UI. Without it, the macOS build is a test build that
# shows the UI of the Switch.
option(TWINLEAD_MAC_APP "Build the program of the macOS app" OFF)
if (TWINLEAD_MAC_APP)
    target_compile_definitions(${PROJECT_NAME} PRIVATE TWINLEAD_MAC_APP)
endif ()

# Resources. The build puts the app resources and the Borealis resources that the app needs
# into one folder. The desktop build reads it from ./resources. The Switch build puts it in romfs.
set(STAGED_RESOURCES ${CMAKE_BINARY_DIR}/resources)
set(BOREALIS_RESOURCES ${BOREALIS_DIR}/resources)
set(STAGE_COMMANDS
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${STAGED_RESOURCES}
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/resources ${STAGED_RESOURCES}
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${BOREALIS_RESOURCES}/material ${STAGED_RESOURCES}/material
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${BOREALIS_RESOURCES}/img/sys ${STAGED_RESOURCES}/img/sys)
# The app has its own i18n/<locale>/hints.json, with the labels that Borealis uses (for example "OK"
# and "Cancel"). It does not use the file of Borealis, so the app controls all of its text.
if (PLATFORM_DESKTOP)
    # The Switch uses its system font. The desktop builds need font files. resources-desktop has
    # open fonts (see scripts/make-fonts.py). The Borealis fonts are the fonts of the Switch and
    # belong to Nintendo, so only the macOS test build gets them. It shows the UI of the Switch.
    list(APPEND STAGE_COMMANDS
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/resources-desktop ${STAGED_RESOURCES})
    if (APPLE AND NOT TWINLEAD_MAC_APP)
        list(APPEND STAGE_COMMANDS
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${BOREALIS_RESOURCES}/font ${STAGED_RESOURCES}/font)
    endif ()
endif ()
add_custom_target(${PROJECT_NAME}.resources ${STAGE_COMMANDS} VERBATIM)
add_dependencies(${PROJECT_NAME} ${PROJECT_NAME}.resources)

if (PLATFORM_SWITCH)
    add_custom_target(${PROJECT_NAME}.nro ALL DEPENDS ${PROJECT_NAME} ${PROJECT_ICON}
        COMMAND ${NX_NACPTOOL_EXE} --create "twinlead" "${PROJECT_AUTHOR}"
            "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_ALTER}" ${PROJECT_NAME}.nacp
        COMMAND ${NX_ELF2NRO_EXE} ${PROJECT_NAME}.elf ${PROJECT_NAME}.nro
            --icon=${PROJECT_ICON} --nacp=${PROJECT_NAME}.nacp --romfsdir=${STAGED_RESOURCES}
        VERBATIM)
endif ()
