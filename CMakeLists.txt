cmake_minimum_required(VERSION 3.20)

project(spikeout-recomp
    VERSION 0.2.127
    DESCRIPTION "Static recompilation of Sega Model 3 Spikeout"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Apple's libc++ keeps C++20's std::jthread and std::stop_token (the network code's threads) behind its experimental
# switch; they are in its headers only (nothing more to link).
if(APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fexperimental-library>)
endif()
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SPIKEOUT_BUILD_TESTS "Build unit tests" ON)
option(SPIKEOUT_TEST_COURSE "Include the experimental test course" OFF)
option(SPIKEOUT_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

# Windows with MinGW: GCC's own runtime (libstdc++, libgcc, winpthread) built
# into each program, so a download runs on a PC without GCC installed.
if(MINGW)
    option(SPIKEOUT_STATIC_RUNTIME "Link GCC's runtime into the programs (MinGW)" ON)
    if(SPIKEOUT_STATIC_RUNTIME)
        add_link_options(-static)
    endif()
endif()

add_library(spikeout_warnings INTERFACE)
if(MSVC)
    target_compile_options(spikeout_warnings INTERFACE /W4 /permissive- /utf-8)
    if(SPIKEOUT_WARNINGS_AS_ERRORS)
        target_compile_options(spikeout_warnings INTERFACE /WX)
    endif()
else()
    target_compile_options(spikeout_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
    if(SPIKEOUT_WARNINGS_AS_ERRORS)
        target_compile_options(spikeout_warnings INTERFACE -Werror)
    endif()
endif()

# PowerPC 603e decoder and disassembler (the front end of the recompiler).
add_library(ppc
    src/ppc/decoder.cpp
    src/ppc/disasm.cpp
    src/ppc/timing.cpp)
target_include_directories(ppc PUBLIC src)
target_link_libraries(ppc PRIVATE spikeout_warnings)

# Model 3 runtime: memory map, ROM loading, game definitions.
add_library(m3runtime
    src/runtime/bus.cpp
    src/runtime/netboard.cpp
    src/runtime/jtag.cpp
    src/runtime/commboard.cpp
    src/runtime/eeprom.cpp
    src/runtime/rtc.cpp
    src/runtime/tilegen.cpp
    src/runtime/tile_sides.cpp
    src/runtime/widescreen.cpp
    src/runtime/real3d.cpp
    src/runtime/real3d_render.cpp
    src/runtime/real3d_scene.cpp
    src/runtime/real3d_interp.cpp
    src/runtime/scsp.cpp
    src/runtime/soundboard.cpp
    src/runtime/dsb2.cpp
    src/runtime/crypt315_5881.cpp
    src/runtime/memory_map.cpp
    src/runtime/rom.cpp
    src/runtime/zip.cpp
    src/runtime/usart8251.cpp
    src/runtime/watched_memory.cpp
    src/runtime/snapshots.cpp
    src/runtime/cpu_time.cpp
    src/runtime/host_sampler.cpp
    src/runtime/memory_free.cpp
    src/games/games.cpp
    src/games/spikeofe.cpp
    src/games/spikeofe_camera.cpp
    src/games/spikeofe_models.cpp)
# Package the original user-supplied recording as part of the executable.
set(mikhail_voice "${CMAKE_CURRENT_SOURCE_DIR}/assets/announcer/mikhail.mp3")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${mikhail_voice}")
file(READ "${mikhail_voice}" voice_hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," voice_bytes "${voice_hex}")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/mikhail_announcer.inc" "${voice_bytes}")
set(mikhail_thank_you_voice "${CMAKE_CURRENT_SOURCE_DIR}/assets/announcer/mikhail-thank-you.mp3")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${mikhail_thank_you_voice}")
file(READ "${mikhail_thank_you_voice}" thank_you_hex HEX)
string(REGEX REPLACE "(..)" "0x\\1," thank_you_bytes "${thank_you_hex}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/mikhail_thank_you.inc" "${thank_you_bytes}")
target_include_directories(m3runtime PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_include_directories(m3runtime PUBLIC src)
target_link_libraries(m3runtime PUBLIC ppc PRIVATE moira minimp3 spikeout_warnings)

# Network play (docs/netplay.md): UDP sockets, LAN discovery, Mode B sessions.
# The version (shown in the menu and checked for updates, src/net/update.hpp):
# The default is the project version. Release automation can override it with
# its tag without the "v", and local builds can use a "-dev" suffix to skip update checks.
set(SPIKEOUT_VERSION "${PROJECT_VERSION}" CACHE STRING "This build's version (a release: its tag without the v)")
set(SPIKEOUT_RELEASES_URL "https://api.github.com/repos/diygamelab-ai/diygamelab-spikeout-recomp/releases?per_page=30" CACHE STRING "The releases checked for a newer version (GitHub's API)")
add_library(m3net src/net/udp.cpp src/net/session.cpp src/net/direct.cpp src/net/stun.cpp src/net/digest.cpp src/net/compress.cpp src/net/update_versions.cpp)
target_include_directories(m3net PUBLIC src)
target_compile_definitions(m3net PUBLIC SPIKEOUT_VERSION="${SPIKEOUT_VERSION}")
target_link_libraries(m3net PRIVATE spikeout_warnings)
find_package(Threads REQUIRED)
target_link_libraries(m3net PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(m3net PRIVATE ws2_32 iphlpapi winmm) # (winmm: timeBeginPeriod, direct connect's room)
endif()

# zstd (BSD-3-Clause, Meta), downloaded and built with the project:
# network play sends save states compressed (a player joining a game in
# progress, a machine that went out of step).
include(FetchContent)
set(UTF8PROC_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(utf8proc
    GIT_REPOSITORY https://github.com/JuliaStrings/utf8proc.git
    GIT_TAG v2.10.0
    GIT_SHALLOW TRUE
    SYSTEM)
FetchContent_MakeAvailable(utf8proc)
target_link_libraries(m3net PUBLIC utf8proc)

set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ZSTD_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(ZSTD_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(ZSTD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ZSTD_LEGACY_SUPPORT OFF CACHE BOOL "" FORCE)
set(ZSTD_MULTITHREAD_SUPPORT OFF CACHE BOOL "" FORCE)
FetchContent_Declare(zstd
    GIT_REPOSITORY https://github.com/facebook/zstd.git
    GIT_TAG v1.5.7
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR build/cmake)
FetchContent_MakeAvailable(zstd)
target_link_libraries(m3net PUBLIC libzstd_static)
target_include_directories(m3net PUBLIC ${zstd_SOURCE_DIR}/lib)

# Monocypher 4.0.2 (CC0 or BSD-2-Clause, Loup Vaillant and others; third_party/monocypher, from its GitHub tag):
# a report's network game recording locked to the project owner's key (tools/report_lock.hpp).
enable_language(C)
add_library(monocypher STATIC third_party/monocypher/monocypher.c)
target_include_directories(monocypher SYSTEM PUBLIC third_party/monocypher)
if(MSVC)
    target_compile_options(monocypher PRIVATE /w)
else()
    target_compile_options(monocypher PRIVATE -w)
endif()
target_link_libraries(m3net PUBLIC monocypher)
if(WIN32)
    target_link_libraries(m3net PUBLIC bcrypt) # (BCryptGenRandom: the lock's random bytes)
endif()

# The internet lobby's client (src/net/lobby.cpp): a WebSocket over TLS to
# the lobby Worker (lobby/), through libcurl (curl license): the system's if
# CMake finds it and it speaks wss, else built with the project: on Windows'
# own TLS (Schannel), elsewhere on OpenSSL. Without it, LAN play only. The
# lobby's address is fixed in the build (players can't change it).
include(FetchContent)
option(SPIKEOUT_LOBBY "Build the internet lobby client (libcurl)" ON)
set(SPIKEOUT_LOBBY_URL "wss://spikeout-lobby.spikeout-lobby.workers.dev/v1/lobby" CACHE STRING "The internet lobby (wss://.../v1/lobby; lobby/, on the owner's Cloudflare account)")
if(SPIKEOUT_LOBBY)
    # A system libcurl must speak wss: WebSockets are on by default from curl
    # 8.11, and older builds (Ubuntu 24.04's 8.5, macOS's) leave them out yet
    # still declare curl_ws_send, which then says "Unsupported protocol". So
    # it's asked, by running it (cmake/curl_probe: in a directory of its own,
    # so a curl found there and not wanted leaves no target behind).
    add_subdirectory(cmake/curl_probe)
    set(CURL_FOUND OFF)
    if(SPIKEOUT_SYSTEM_CURL)
        find_package(CURL REQUIRED)
    elseif(SPIKEOUT_SYSTEM_CURL_SEEN)
        message(STATUS "The system's libcurl doesn't speak wss (no WebSockets): curl built with the project")
    endif()
    if(NOT CURL_FOUND AND NOT WIN32)
        if(APPLE AND NOT OPENSSL_ROOT_DIR) # (Homebrew's, which CMake doesn't look in)
            execute_process(COMMAND brew --prefix openssl@3 OUTPUT_VARIABLE _ssl OUTPUT_STRIP_TRAILING_WHITESPACE
                            ERROR_QUIET RESULT_VARIABLE _ssl_found)
            if(_ssl_found EQUAL 0 AND EXISTS "${_ssl}")
                set(OPENSSL_ROOT_DIR "${_ssl}")
            endif()
        endif()
        find_package(OpenSSL QUIET)
        if(NOT OPENSSL_FOUND)
            message(STATUS "No OpenSSL to build curl on")
            set(SPIKEOUT_LOBBY OFF)
        endif()
    endif()
    if(NOT CURL_FOUND AND SPIKEOUT_LOBBY)
        set(BUILD_CURL_EXE OFF CACHE BOOL "" FORCE)
        set(BUILD_LIBCURL_DOCS OFF CACHE BOOL "" FORCE)
        set(BUILD_MISC_DOCS OFF CACHE BOOL "" FORCE)
        set(ENABLE_CURL_MANUAL OFF CACHE BOOL "" FORCE)
        set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
        set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
        set(CURL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
        if(WIN32)
            set(CURL_USE_SCHANNEL ON CACHE BOOL "" FORCE)
            set(CURL_USE_OPENSSL OFF CACHE BOOL "" FORCE)
        else()
            set(CURL_USE_OPENSSL ON CACHE BOOL "" FORCE)
        endif()
        set(CURL_USE_LIBPSL OFF CACHE BOOL "" FORCE)
        set(CURL_USE_LIBSSH2 OFF CACHE BOOL "" FORCE)
        set(USE_LIBIDN2 OFF CACHE BOOL "" FORCE)
        set(USE_NGHTTP2 OFF CACHE BOOL "" FORCE)
        set(CURL_ZLIB OFF CACHE BOOL "" FORCE)
        set(CURL_BROTLI OFF CACHE BOOL "" FORCE)
        set(CURL_ZSTD OFF CACHE BOOL "" FORCE)
        set(HTTP_ONLY ON CACHE BOOL "" FORCE)
        set(CURL_ENABLE_EXPORT_TARGET OFF CACHE BOOL "" FORCE)
        set(_shared ${BUILD_SHARED_LIBS})
        set(BUILD_SHARED_LIBS OFF)
        FetchContent_Declare(curl
            GIT_REPOSITORY https://github.com/curl/curl.git
            GIT_TAG curl-8_15_0
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(curl)
        set(BUILD_SHARED_LIBS ${_shared})
    endif()
endif()
if(SPIKEOUT_LOBBY AND TARGET CURL::libcurl)
    target_sources(m3net PRIVATE src/net/voice_service.cpp)
    target_sources(m3net PRIVATE src/net/lobby.cpp src/net/update.cpp)
    target_link_libraries(m3net PUBLIC CURL::libcurl)
    target_compile_definitions(m3net PUBLIC SPIKEOUT_LOBBY SPIKEOUT_LOBBY_URL="${SPIKEOUT_LOBBY_URL}"
                               SPIKEOUT_RELEASES_URL="${SPIKEOUT_RELEASES_URL}")
else()
    target_sources(m3net PRIVATE src/net/voice_service_none.cpp src/net/lobby_none.cpp)
    message(STATUS "No libcurl: the internet lobby is left out (LAN play only)")
endif()

# Public client ID of the DIY Game Lab GitHub App installed on the fork.
set(SPIKEOUT_DIY_REPORT_CLIENT_ID "Iv23liMiu6EutDaLdpA7" CACHE STRING "Client ID of the DIY Game Lab issue reporting GitHub App")
set(SPIKEOUT_SUPPORT_URL "https://spikeout-support.diygamelab.com" CACHE STRING "HTTPS origin of the DIY problem report service")
if(SPIKEOUT_LOBBY AND TARGET CURL::libcurl)
    target_sources(m3net PRIVATE src/net/report.cpp)
    target_compile_definitions(m3net PRIVATE SPIKEOUT_DIY_REPORT_CLIENT_ID="${SPIKEOUT_DIY_REPORT_CLIENT_ID}"
                               SPIKEOUT_SUPPORT_URL="${SPIKEOUT_SUPPORT_URL}")
else()
    target_sources(m3net PRIVATE src/net/report_none.cpp)
endif()

# The in-game update (src/net/install.hpp, docs/updating.md): a newer release downloaded, checked against the
# project's update key (Monocypher EdDSA; tools/update_sign.c signs the downloads in the release workflow), put in
# place of the program and started. SPIKEOUT_UPDATE_KEY: the public key (hex); empty: the game never installs.
set(SPIKEOUT_UPDATE_KEY "8014c39077a12fd2098122f32f67d234e365522a90f1e6371cfff03632a3bcd6" CACHE STRING "DIY Game Lab public update signing key; empty: no in-game installing")
add_library(m3install src/net/install.cpp)
target_link_libraries(m3install PUBLIC m3net m3runtime PRIVATE spikeout_warnings)
target_compile_definitions(m3install PRIVATE SPIKEOUT_UPDATE_KEY="${SPIKEOUT_UPDATE_KEY}")
if(SPIKEOUT_LOBBY AND TARGET CURL::libcurl)
    target_sources(m3install PRIVATE src/net/install_download.cpp)
else()
    target_sources(m3install PRIVATE src/net/install_download_none.cpp)
endif()
# The signer (C only: the release workflow builds it with cc, without CMake)
add_executable(update_sign tools/update_sign.c)
target_link_libraries(update_sign PRIVATE monocypher)
target_include_directories(update_sign PRIVATE src)
if(WIN32)
    target_link_libraries(update_sign PRIVATE bcrypt)
endif()

# Moira 68000 core (MIT, Dirk W. Hoffmann, v3.0; third_party/moira) for the
# network board's 68000. Musashi was rejected: its bundled SoftFloat 2b
# license has a disputed indemnity clause.
# minimp3 (CC0, lieff/minimp3, third_party/minimp3): decodes the music
# board's MPEG audio.
add_library(minimp3 STATIC third_party/minimp3/minimp3.cpp)
target_include_directories(minimp3 SYSTEM PUBLIC third_party/minimp3)
if(MSVC)
    target_compile_options(minimp3 PRIVATE /w)
else()
    target_compile_options(minimp3 PRIVATE -w)
endif()

add_library(moira STATIC third_party/moira/Moira.cpp third_party/moira/MoiraDebugger.cpp)
target_include_directories(moira SYSTEM PUBLIC third_party/moira)
if(MSVC)
    target_compile_options(moira PRIVATE /bigobj /w)
else()
    target_compile_options(moira PRIVATE -w)
    if(MINGW)
        target_compile_options(moira PRIVATE -Wa,-mbig-obj)
    endif()
endif()

# Static analysis: control flow (functions, blocks, jump tables).
add_library(analysis
    src/analysis/code_image.cpp
    src/analysis/control_flow.cpp
    src/analysis/boot_image.cpp)
target_include_directories(analysis PUBLIC src)
target_link_libraries(analysis PUBLIC ppc m3runtime PRIVATE spikeout_warnings)

# Recompiled code has to give the same floating-point results on every
# machine (save states and rollback netplay compare state across them), so
# separate multiplies and adds must never be fused into FMA instructions.
# MSVC doesn't contract by default.
add_library(spikeout_fp INTERFACE)
if(NOT MSVC)
    target_compile_options(spikeout_fp INTERFACE -ffp-contract=off)
endif()

# What recompiled code runs against (CPU state, bus, function table).
# Linking it brings in spikeout_fp for the generated code.
add_library(recomp_runtime src/recomp/context.cpp src/recomp/frame_timing.cpp src/games/spikeofe_hooks.cpp
    src/games/native_character_art.cpp)
if(SPIKEOUT_TEST_COURSE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(night_sky_asset "${CMAKE_CURRENT_SOURCE_DIR}/assets/custom-stage/night-sky-008.bgra.zst")
    set(night_sky_header "${CMAKE_CURRENT_BINARY_DIR}/generated/course_night_sky_data.hpp")
    add_custom_command(
        OUTPUT "${night_sky_header}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed-course-sky.py"
                "${night_sky_asset}" "${night_sky_header}"
        DEPENDS tools/embed-course-sky.py "${night_sky_asset}"
        VERBATIM)
    target_sources(m3runtime PRIVATE src/runtime/course_night_sky.cpp "${night_sky_header}")
    set(wall_texture_asset "${CMAKE_CURRENT_SOURCE_DIR}/assets/custom-stage/holiday-wall.rgb5.zst")
    set(wall_texture_header "${CMAKE_CURRENT_BINARY_DIR}/generated/course_wall_texture_data.hpp")
    add_custom_command(
        OUTPUT "${wall_texture_header}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed-course-sky.py"
                "${wall_texture_asset}" "${wall_texture_header}" kWallTextureData
        DEPENDS tools/embed-course-sky.py "${wall_texture_asset}"
        VERBATIM)
    target_sources(m3runtime PRIVATE src/runtime/course_wall_textures.cpp "${wall_texture_header}")
    target_include_directories(m3runtime PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated" "${zstd_SOURCE_DIR}/lib")
    target_link_libraries(m3runtime PRIVATE libzstd_static)
    set(test_course_header "${CMAKE_CURRENT_BINARY_DIR}/generated/test_course_data.hpp")
    add_custom_command(
        OUTPUT "${test_course_header}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare-custom-area.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/custom-stage/test-course.json" all "${test_course_header}" --header
        DEPENDS tools/prepare-custom-area.py assets/custom-stage/test-course.json
        VERBATIM)
    target_sources(recomp_runtime PRIVATE src/games/spikeofe_test_course.cpp "${test_course_header}")
    target_include_directories(recomp_runtime PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_compile_definitions(recomp_runtime PUBLIC SPIKEOUT_TEST_COURSE)
    target_compile_definitions(m3runtime PUBLIC SPIKEOUT_TEST_COURSE)
endif()
target_include_directories(recomp_runtime PUBLIC src)
target_link_libraries(recomp_runtime PUBLIC ppc m3runtime spikeout_fp PRIVATE spikeout_warnings)

# The lifter: analyzed PowerPC code -> C++ source.
add_library(recomp_lifter src/recomp/lifter.cpp)
target_include_directories(recomp_lifter PUBLIC src)
target_link_libraries(recomp_lifter PUBLIC analysis PRIVATE spikeout_warnings)

add_executable(ppcdis tools/ppcdis.cpp)
target_link_libraries(ppcdis PRIVATE ppc spikeout_warnings)

add_executable(romcheck tools/romcheck.cpp)
target_link_libraries(romcheck PRIVATE m3runtime spikeout_warnings)

# The network sessions alone on simulated lines (docs/sending.md, "How to test it").
add_executable(netbench tools/netbench.cpp)
target_link_libraries(netbench PRIVATE m3net spikeout_warnings)

add_executable(codemap tools/codemap.cpp)
target_link_libraries(codemap PRIVATE analysis spikeout_warnings)

add_executable(ppcrecomp tools/ppcrecomp.cpp)
target_link_libraries(ppcrecomp PRIVATE recomp_lifter spikeout_warnings)

# SDL3, for the window and the GPU renderer: from the system if CMake finds
# it, otherwise downloaded and built with the project (zlib license).
option(SPIKEOUT_FRONTEND "Build the spikeout window (SDL3)" ON)
option(SPIKEOUT_GPU "Build the GPU renderer (SDL GPU: Vulkan, Metal)" ON)
if(APPLE AND SPIKEOUT_FRONTEND)
    enable_language(OBJCXX)
endif()
include(FetchContent)
if(SPIKEOUT_FRONTEND OR SPIKEOUT_GPU)
    # On macOS use the bundled SDL so controller pairing can identify IOKit devices.
    if(NOT APPLE)
        find_package(SDL3 3.4.0 CONFIG QUIET)
    endif()
    if(APPLE OR NOT SDL3_FOUND)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
        set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(SDL3
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG release-3.4.16
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(SDL3)
        if(APPLE)
            find_package(Git REQUIRED)
            set(sdl_controller_patch "${CMAKE_CURRENT_SOURCE_DIR}/cmake/sdl-macos-controller-path.patch")
            execute_process(COMMAND "${GIT_EXECUTABLE}" apply --reverse --check "${sdl_controller_patch}"
                WORKING_DIRECTORY "${sdl3_SOURCE_DIR}" RESULT_VARIABLE sdl_controller_patch_applied)
            if(NOT sdl_controller_patch_applied EQUAL 0)
                execute_process(COMMAND "${GIT_EXECUTABLE}" apply "${sdl_controller_patch}"
                    WORKING_DIRECTORY "${sdl3_SOURCE_DIR}" RESULT_VARIABLE sdl_controller_patch_result)
                if(NOT sdl_controller_patch_result EQUAL 0)
                    message(FATAL_ERROR "Could not patch SDL's macOS controller path")
                endif()
            endif()
        endif()
    endif()
endif()

# All fork builds use the same DIY Game Lab logo. CMake embeds the PNG for
# SDL and adds the generated Explorer resource to Windows executables.
if(SPIKEOUT_FRONTEND)
    # SDL handles PNG itself. Build just the GIF decoder from SDL_image.
    function(spikeout_fetch_gif_decoder)
        set(BUILD_SHARED_LIBS OFF)
        foreach(codec ANI AVIF BMP JPG JXL LBM PCX PNG PNM QOI SVG TGA TIF WEBP XCF XPM XV)
            set(SDLIMAGE_${codec} OFF CACHE BOOL "" FORCE)
        endforeach()
        foreach(option BACKEND_IMAGEIO BACKEND_STB BACKEND_WIC GIF_SAVE SAMPLES TESTS VENDORED)
            set(SDLIMAGE_${option} OFF CACHE BOOL "" FORCE)
        endforeach()
        set(SDLIMAGE_GIF ON CACHE BOOL "" FORCE)
        FetchContent_Declare(SDL3_image
            GIT_REPOSITORY https://github.com/libsdl-org/SDL_image.git
            GIT_TAG release-3.4.10
            GIT_SHALLOW TRUE
            GIT_SUBMODULES "")
        FetchContent_MakeAvailable(SDL3_image)
    endfunction()
    spikeout_fetch_gif_decoder()

    set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(opus GIT_REPOSITORY https://github.com/xiph/opus.git GIT_TAG v1.5.2 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(opus)
    set(app_icon_cpp ${CMAKE_BINARY_DIR}/app_icon/app_icon_png.cpp)
    set(app_icon_png "${CMAKE_SOURCE_DIR}/assets/icon/diygamelab.png")
    if(WIN32)
        set(app_icon_ico "${CMAKE_SOURCE_DIR}/assets/icon/diygamelab.ico")
        set(app_icon_rc "${CMAKE_BINARY_DIR}/app_icon/diygamelab.rc")
        file(WRITE "${app_icon_rc}" "IDI_APP ICON \"${app_icon_ico}\"\n")
        set_property(SOURCE "${app_icon_rc}" APPEND PROPERTY OBJECT_DEPENDS "${app_icon_ico}")
    endif()
    add_custom_command(
        OUTPUT ${app_icon_cpp}
        COMMAND ${CMAKE_COMMAND} -DNAME=app_icon_png "-DIN=${app_icon_png}" -DOUT=${app_icon_cpp}
                -P ${CMAKE_SOURCE_DIR}/cmake/embed_file.cmake
        DEPENDS "${app_icon_png}" ${CMAKE_SOURCE_DIR}/cmake/embed_file.cmake
        COMMENT "Embedding the app's icon"
        VERBATIM)
    add_library(app_icon STATIC ${app_icon_cpp})
    target_include_directories(app_icon PUBLIC src)
    if(WIN32)
        enable_language(RC)
    endif()
endif()
set(SPIKEOUT_MANUAL_REPORT_PUBLIC_KEY "" CACHE STRING "Public key for replay attachments in manually saved support ZIPs")
if(SPIKEOUT_FRONTEND)
    # Keep the original header on disk. The DIY frontend compiles a copy whose only
    # difference is the recipient chosen for an existing Communication error snapshot.
    set(original_problem_report "${CMAKE_CURRENT_SOURCE_DIR}/tools/problem_report.hpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${original_problem_report}")
    file(READ "${original_problem_report}" diy_problem_report)
    set(native_recipient "        const auto owner = lock::owner_key();\n        const std::vector<uint8_t> locked")
    string(FIND "${diy_problem_report}" "${native_recipient}" native_recipient_at)
    if(native_recipient_at EQUAL -1)
        message(FATAL_ERROR "Original problem report recipient selection has changed")
    endif()
    string(REPLACE "${native_recipient}" [=[
        const bool communication_snapshot = n.kind == "comm-error" &&
            std::any_of(n.files.begin(), n.files.end(), [](const auto& file) {
                return file.first == "comm-error.state" && !file.second.empty();
            });
        auto owner = communication_snapshot ? lock::key_from_hex(SPIKEOUT_MANUAL_REPORT_PUBLIC_KEY) : lock::owner_key();
        if (communication_snapshot && !owner) owner = lock::owner_key();
        const std::vector<uint8_t> locked]=] diy_problem_report "${diy_problem_report}")
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/diy_problem_report.hpp"
        CONTENT "${diy_problem_report}")
    set(original_window "${CMAKE_CURRENT_SOURCE_DIR}/tools/spikeout.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${original_window}")
    file(READ "${original_window}" diy_window)
    string(REPLACE [=[#include "problem_report.hpp"]=] [=[#include "diy_problem_report.hpp"]=] diy_window "${diy_window}")
    set(diy_window_source "${CMAKE_CURRENT_BINARY_DIR}/generated/diy_spikeout.cpp")
    file(GENERATE OUTPUT "${diy_window_source}" CONTENT "${diy_window}")
endif()
function(spikeout_window_app target)
    target_include_directories(${target} PRIVATE tools "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_compile_definitions(${target} PRIVATE SPIKEOUT_MANUAL_REPORT_PUBLIC_KEY="${SPIKEOUT_MANUAL_REPORT_PUBLIC_KEY}")
    target_link_libraries(${target} PRIVATE app_icon Opus::opus)
    # (Windows: a program with no console window of its own; spikeout.cpp prints to the one it was started from)
    set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE ON)
    if(WIN32)
        target_sources(${target} PRIVATE "${app_icon_rc}")
        target_link_libraries(${target} PRIVATE dbghelp) # (tools/player_report.hpp: a crash's minidump)
    elseif(APPLE)
        find_library(avfoundation AVFoundation REQUIRED)
        target_sources(${target} PRIVATE tools/microphone_permission.mm)
        target_link_libraries(${target} PRIVATE "${avfoundation}")
    endif()
endfunction()

# The GPU renderer. Its shaders (src/gpu/shaders, GLSL) are compiled at build
# time to SPIR-V for Vulkan with glslang (BSD-3-Clause and others) and to
# Metal source with SPIRV-Cross (Apache-2.0), both downloaded as build tools.
if(SPIKEOUT_GPU)
    set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
    set(ENABLE_GLSLANG_BINARIES ON CACHE BOOL "" FORCE)
    set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
    set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
    set(ENABLE_SPVREMAPPER OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(glslang
        GIT_REPOSITORY https://github.com/KhronosGroup/glslang.git
        GIT_TAG 16.4.0
        GIT_SHALLOW TRUE)
    set(SPIRV_CROSS_CLI ON CACHE BOOL "" FORCE)
    foreach(part GLSL HLSL MSL CPP REFLECT UTIL) # the command-line tool needs them all
        set(SPIRV_CROSS_ENABLE_${part} ON CACHE BOOL "" FORCE)
    endforeach()
    set(SPIRV_CROSS_STATIC ON CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_SHARED OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_C_API OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_SKIP_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_Declare(spirv_cross
        GIT_REPOSITORY https://github.com/KhronosGroup/SPIRV-Cross.git
        GIT_TAG vulkan-sdk-1.4.350.0
        GIT_SHALLOW TRUE)
    if(CMAKE_CROSSCOMPILING)
        set(SPIKEOUT_HOST_GLSLANG "" CACHE FILEPATH "Runnable host glslang")
        set(SPIKEOUT_HOST_SPIRV_CROSS "" CACHE FILEPATH "Runnable host spirv-cross")
        if(NOT EXISTS "${SPIKEOUT_HOST_GLSLANG}" OR NOT EXISTS "${SPIKEOUT_HOST_SPIRV_CROSS}")
            message(FATAL_ERROR "Set SPIKEOUT_HOST_GLSLANG and SPIKEOUT_HOST_SPIRV_CROSS to native shader tools")
        endif()
        set(shader_glslang "${SPIKEOUT_HOST_GLSLANG}")
        set(shader_spirv_cross "${SPIKEOUT_HOST_SPIRV_CROSS}")
        set(shader_tools "${shader_glslang}" "${shader_spirv_cross}")
    else()
        FetchContent_MakeAvailable(glslang spirv_cross)
        set(shader_glslang $<TARGET_FILE:glslang-standalone>)
        set(shader_spirv_cross $<TARGET_FILE:spirv-cross>)
        set(shader_tools glslang-standalone spirv-cross)
    endif()

    set(shader_dir ${CMAKE_SOURCE_DIR}/src/gpu/shaders)
    set(shader_out ${CMAKE_BINARY_DIR}/shaders)
    file(MAKE_DIRECTORY ${shader_out})
    # FILE, or FILE@DEFINE@...: a variant built with those defines set,
    # named file_define..._stage (scene.frag@OPAQUE -> scene_opaque_frag).
    set(shaders present.vert present.frag scene.vert scene.frag scene.frag@OPAQUE scene.frag@QUADS
        scene.frag@OPAQUE@QUADS scene.frag@QUADS@BOUNDED scene.frag@OPAQUE@QUADS@BOUNDED background_fog.frag composite.frag screen.frag)
    if(SPIKEOUT_TEST_COURSE)
        list(APPEND shaders course_night_sky.frag)
    endif()
    file(GLOB shader_includes ${shader_dir}/*.glsl)
    set(shader_sources)
    foreach(entry ${shaders})
        string(REPLACE "@" ";" parts ${entry})
        list(GET parts 0 shader)
        string(REGEX REPLACE "\\.(vert|frag)$" "" base ${shader})
        string(REGEX MATCH "(vert|frag)$" stage ${shader})
        set(defines)
        set(name ${base})
        list(REMOVE_AT parts 0)
        foreach(define ${parts})
            list(APPEND defines -D${define})
            string(TOLOWER ${define} lower)
            set(name ${name}_${lower})
        endforeach()
        if(SPIKEOUT_TEST_COURSE AND shader STREQUAL "scene.frag")
            list(APPEND defines -DCOURSE_WALL)
        endif()
        set(name ${name}_${stage})
        set(spv ${shader_out}/${name}.spv)
        set(metal_spv ${shader_out}/${name}_metal.spv) # (with METAL: Metal's binding numbers)
        set(msl ${shader_out}/${name}.msl)
        set(cpp ${shader_out}/${name}.cpp)
        add_custom_command(
            OUTPUT ${cpp}
            COMMAND "${shader_glslang}" -V --target-env vulkan1.0 -I${shader_dir} ${defines}
                    -o ${spv} ${shader_dir}/${shader}
            COMMAND "${shader_glslang}" -V --target-env vulkan1.0 -I${shader_dir} ${defines} -DMETAL
                    -o ${metal_spv} ${shader_dir}/${shader}
            COMMAND "${shader_spirv_cross}" ${metal_spv} --msl --msl-version 20100 --msl-decoration-binding --output ${msl}
            COMMAND ${CMAKE_COMMAND} -DNAME=${name} -DSPV=${spv} -DMSL=${msl} -DOUT=${cpp}
                    -P ${CMAKE_SOURCE_DIR}/cmake/embed_shader.cmake
            DEPENDS ${shader_dir}/${shader} ${shader_includes} ${CMAKE_SOURCE_DIR}/cmake/embed_shader.cmake
                    ${shader_tools}
            COMMENT "Compiling shader ${name}"
            VERBATIM)
        list(APPEND shader_sources ${cpp})
    endforeach()

    # The in-game menu: RmlUi (MIT) with FreeType (FreeType License) for its
    # text, drawn through RmlUi's SDL GPU renderer (third_party/rmlui_sdl_gpu).
    # Its page, style and fonts (assets/) are embedded in the program.
    set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
    set(SKIP_INSTALL_ALL ON CACHE BOOL "" FORCE)
    FetchContent_Declare(freetype
        GIT_REPOSITORY https://github.com/freetype/freetype.git
        GIT_TAG VER-2-14-2
        GIT_SHALLOW TRUE
        SYSTEM)
    FetchContent_MakeAvailable(freetype)
    if(NOT TARGET Freetype::Freetype)
        add_library(Freetype::Freetype ALIAS freetype)
    endif()
    set(CMAKE_DISABLE_FIND_PACKAGE_Freetype ON) # RmlUi takes the one above
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(RMLUI_SAMPLES OFF CACHE BOOL "" FORCE)
    set(RMLUI_FONT_ENGINE "freetype" CACHE STRING "" FORCE)
    set(RMLUI_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(rmlui
        GIT_REPOSITORY https://github.com/mikke89/RmlUi.git
        GIT_TAG 6.3
        GIT_SHALLOW TRUE
        SYSTEM)
    FetchContent_MakeAvailable(rmlui)

    set(ui_out ${CMAKE_BINARY_DIR}/ui)
    file(MAKE_DIRECTORY ${ui_out})
    set(ui_sources)
    foreach(entry menu_rml:ui/menu.rml menu_rcss:ui/menu.rcss font_medium:fonts/BarlowCondensed-Medium.ttf
                  font_semibold:fonts/BarlowCondensed-SemiBold.ttf font_bold_italic:fonts/BarlowCondensed-BoldItalic.ttf
                  flags_png:ui/flags.png flags_rcss:ui/flags.rcss platforms_png:ui/platforms.png platforms_rcss:ui/platforms.rcss
                  controller_db:controllers/gamecontrollerdb.txt mic_speaking:ui/mic-speaking.png mic_off:ui/mic-off.png
                  friendly_hit:ui/friendly-hit.png friendly_ko:ui/friendly-ko.png)
        string(REPLACE ":" ";" parts ${entry})
        list(GET parts 0 name)
        list(GET parts 1 file)
        set(cpp ${ui_out}/${name}.cpp)
        add_custom_command(
            OUTPUT ${cpp}
            COMMAND ${CMAKE_COMMAND} -DNAME=${name} -DIN=${CMAKE_SOURCE_DIR}/assets/${file} -DOUT=${cpp}
                    -P ${CMAKE_SOURCE_DIR}/cmake/embed_file.cmake
            DEPENDS ${CMAKE_SOURCE_DIR}/assets/${file} ${CMAKE_SOURCE_DIR}/cmake/embed_file.cmake
            COMMENT "Embedding ${file}"
            VERBATIM)
        list(APPEND ui_sources ${cpp})
    endforeach()
    add_library(rmlui_sdl_gpu STATIC third_party/rmlui_sdl_gpu/RmlUi_Renderer_SDL_GPU.cpp)
    target_include_directories(rmlui_sdl_gpu SYSTEM PUBLIC third_party/rmlui_sdl_gpu)
    target_link_libraries(rmlui_sdl_gpu PUBLIC RmlUi::RmlUi SDL3::SDL3)
    if(MSVC)
        target_compile_options(rmlui_sdl_gpu PRIVATE /w)
    else()
        target_compile_options(rmlui_sdl_gpu PRIVATE -w)
    endif()
    # (Project Nayuki's QR Code generator, MIT, third_party/qrcodegen: the GitHub login page's code for a phone)
    add_library(qrcodegen STATIC third_party/qrcodegen/qrcodegen.cpp)
    target_include_directories(qrcodegen SYSTEM PUBLIC third_party/qrcodegen)
    if(MSVC)
        target_compile_options(qrcodegen PRIVATE /w)
    else()
        target_compile_options(qrcodegen PRIVATE -w)
    endif()
    add_library(m3ui src/ui/menu.cpp ${ui_sources})
    target_include_directories(m3ui PUBLIC src)
    target_link_libraries(m3ui PUBLIC SDL3::SDL3 PRIVATE rmlui_sdl_gpu RmlUi::RmlUi qrcodegen Freetype::Freetype spikeout_warnings)

    add_library(m3gpu src/gpu/present.cpp src/gpu/real3d_gpu.cpp ${shader_sources})
    target_include_directories(m3gpu PUBLIC src)
    target_link_libraries(m3gpu PUBLIC SDL3::SDL3 m3runtime PRIVATE spikeout_warnings)
endif()

# frame3d: a 3D frame dump drawn by our renderers, to compare with Supermodel's (docs/frame-dump.md).
add_executable(frame3d tools/frame3d.cpp)
target_link_libraries(frame3d PRIVATE m3runtime spikeout_warnings)
if(SPIKEOUT_GPU)
    target_link_libraries(frame3d PRIVATE m3gpu)
    target_compile_definitions(frame3d PRIVATE SPIKEOUT_GPU)
endif()

# Code generated from ROM data goes here, never into the source tree.
set(SPIKEOUT_GENERATED_DIR ${CMAKE_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${SPIKEOUT_GENERATED_DIR})

# Folder with your unzipped spikeofe ROM set. When set, the build
# recompiles the boot ROM and adds a test that runs it.
set(SPIKEOUT_ROM_DIR "" CACHE PATH "Folder with the unzipped spikeofe ROM set (enables the boot ROM test)")

if(SPIKEOUT_ROM_DIR)
    # The boot ROM (fixed CROM code, run from reset).
    set(boot_rom_cpp ${SPIKEOUT_GENERATED_DIR}/boot_rom.cpp)
    add_custom_command(
        OUTPUT ${boot_rom_cpp}
        COMMAND ppcrecomp --rom ${SPIKEOUT_ROM_DIR} --segment crom --name boot_rom -o ${boot_rom_cpp}
        DEPENDS ppcrecomp
        COMMENT "Recompiling the boot ROM"
        VERBATIM)
    add_library(boot_rom STATIC ${boot_rom_cpp})
    target_link_libraries(boot_rom PUBLIC recomp_runtime PRIVATE spikeout_warnings)

    # The game: the program the boot ROM copies to RAM, split over several
    # files so they compile in parallel.
    set(game_ram_parts 8)
    set(game_ram_cpp ${SPIKEOUT_GENERATED_DIR}/game_ram.cpp)
    set(game_ram_files ${game_ram_cpp})
    math(EXPR last_part "${game_ram_parts} - 1")
    foreach(i RANGE ${last_part})
        list(APPEND game_ram_files ${SPIKEOUT_GENERATED_DIR}/game_ram_${i}.cpp)
    endforeach()
    add_custom_command(
        OUTPUT ${game_ram_files}
        COMMAND ppcrecomp --rom ${SPIKEOUT_ROM_DIR} --segment ram --scan-pointers --name game_ram
                --split ${game_ram_parts} -o ${game_ram_cpp}
        DEPENDS ppcrecomp
        COMMENT "Recompiling the game"
        VERBATIM)
    add_library(game_ram STATIC ${game_ram_files})
    # Report where FP NaNs start (Context::first_nan_pc); slows the game down.
    option(SPIKEOUT_FP_TRAP "Check every FP result of the recompiled game for NaN" OFF)
    if(SPIKEOUT_FP_TRAP)
        target_compile_definitions(game_ram PRIVATE SPIKEOUT_FP_TRAP)
    endif()
    target_link_libraries(game_ram PUBLIC recomp_runtime PRIVATE spikeout_warnings)
    if(MSVC)
        target_compile_options(game_ram PRIVATE /bigobj)
    endif()

    add_executable(boottest tools/boottest.cpp)
    target_link_libraries(boottest PRIVATE boot_rom spikeout_warnings)

    add_executable(spikebot tools/spikebot.cpp)
    target_link_libraries(spikebot PRIVATE game_ram boot_rom spikeout_warnings)

    add_executable(gamerun tools/gamerun_main.cpp tools/gamerun.cpp)
    target_link_libraries(gamerun PRIVATE game_ram boot_rom m3net spikeout_warnings)
    if(WIN32)
        target_link_libraries(gamerun PRIVATE dbghelp) # (tools/player_report.hpp: GAMERUN_CRASH_DIR's minidump)
    endif()
    if(SPIKEOUT_GPU)
        target_link_libraries(gamerun PRIVATE m3gpu)
        target_compile_definitions(gamerun PRIVATE SPIKEOUT_GPU)
    else()
        target_compile_definitions(gamerun PRIVATE SPIKEOUT_NO_SDL) # (tools/player_report.hpp without SDL)
    endif()

    # The game in a window (SDL3, see above); with SPIKEOUT_GPU it draws
    # through the GPU.
    if(SPIKEOUT_FRONTEND)
        add_executable(spikeout "${diy_window_source}")
        target_link_libraries(spikeout PRIVATE game_ram boot_rom m3net m3install SDL3::SDL3 SDL3_image::SDL3_image-static minimp3 spikeout_warnings)
        spikeout_window_app(spikeout)
        if(SPIKEOUT_GPU)
            target_link_libraries(spikeout PRIVATE m3gpu m3ui)
            target_compile_definitions(spikeout PRIVATE SPIKEOUT_GPU)
        endif()
    endif()
endif()

# Prototype: gamerun-interp, the game run from the player's ROM by a
# pre-decoded interpreter (src/interp): no machine code made at all (for
# systems with no JIT, iOS), no recompiled code built in.
option(SPIKEOUT_INTERP "Build gamerun-interp (pre-decoded interpreter prototype)" ON)
if(SPIKEOUT_INTERP)
    add_library(spikeout_interp src/interp/interp.cpp)
    target_link_libraries(spikeout_interp PUBLIC recomp_runtime analysis PRIVATE spikeout_warnings)
    add_executable(gamerun-interp tools/gamerun_main.cpp tools/gamerun.cpp)
    target_link_libraries(gamerun-interp PRIVATE spikeout_interp m3net spikeout_warnings)
    if(WIN32)
        target_link_libraries(gamerun-interp PRIVATE dbghelp) # (tools/player_report.hpp: GAMERUN_CRASH_DIR's minidump)
    endif()
    target_compile_definitions(gamerun-interp PRIVATE SPIKEOUT_INTERP)
    if(SPIKEOUT_GPU)
        target_link_libraries(gamerun-interp PRIVATE m3gpu)
        target_compile_definitions(gamerun-interp PRIVATE SPIKEOUT_GPU)
    else()
        target_compile_definitions(gamerun-interp PRIVATE SPIKEOUT_NO_SDL) # (tools/player_report.hpp without SDL)
    endif()
endif()

# Prototype (off by default): gamerun-jit, the game translated from the
# player's ROM at start with LLVM (src/jit), no recompiled code built in.
# LLVM: a pinned release built once with this compiler (cmake/llvm.cmake), the
# same on every system; SPIKEOUT_LLVM_SYSTEM=ON uses one found on the system
# instead (LLVM_DIR).
option(SPIKEOUT_LLVM_JIT "Build gamerun-jit (LLVM JIT prototype)" OFF)
if(SPIKEOUT_LLVM_JIT)
    option(SPIKEOUT_LLVM_SYSTEM "Use an LLVM found on the system (LLVM_DIR) instead of building the pinned one" OFF)
    if(NOT SPIKEOUT_LLVM_SYSTEM)
        include(cmake/llvm.cmake)
        spikeout_llvm(LLVM_DIR)
    endif()
    find_package(LLVM REQUIRED CONFIG)
    message(STATUS "LLVM ${LLVM_PACKAGE_VERSION} from ${LLVM_DIR}")
    add_library(spikeout_jit src/jit/ppc_ir.cpp src/jit/jit.cpp)
    target_include_directories(spikeout_jit SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
    separate_arguments(llvm_definitions NATIVE_COMMAND ${LLVM_DEFINITIONS})
    target_compile_definitions(spikeout_jit PRIVATE ${llvm_definitions})
    option(SPIKEOUT_LLVM_SHARED "Link LLVM's shared library instead of its static components" OFF)
    if(SPIKEOUT_LLVM_SHARED)
        set(llvm_libs LLVM)
    else()
        llvm_map_components_to_libnames(llvm_libs orcjit passes native)
    endif()
    target_link_libraries(spikeout_jit PUBLIC recomp_runtime analysis PRIVATE ${llvm_libs} spikeout_warnings)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        # (LLVM 18's headers include <ciso646>, which GCC 15+ warns about with #warning)
        target_compile_options(spikeout_jit PRIVATE -Wno-cpp)
        # (and GCC 13 at -O3 sees "maybe uninitialized" inside LLVM 18's unique_function, a false alarm in its headers)
        target_compile_options(spikeout_jit PRIVATE -Wno-maybe-uninitialized)
    endif()

    add_library(gamerun_jit_core OBJECT tools/gamerun.cpp)
    target_link_libraries(gamerun_jit_core PRIVATE spikeout_jit m3net spikeout_warnings)
    target_compile_definitions(gamerun_jit_core PRIVATE SPIKEOUT_JIT)
    add_executable(gamerun-jit tools/gamerun_main.cpp)
    target_link_libraries(gamerun-jit PRIVATE gamerun_jit_core)
    target_link_libraries(gamerun-jit PRIVATE spikeout_jit m3net spikeout_warnings)
    if(WIN32)
        target_link_libraries(gamerun-jit PRIVATE dbghelp) # (tools/player_report.hpp: GAMERUN_CRASH_DIR's minidump)
    endif()
    if(SPIKEOUT_GPU)
        target_link_libraries(gamerun-jit PRIVATE m3gpu)
        target_link_libraries(gamerun_jit_core PRIVATE m3gpu)
        target_compile_definitions(gamerun_jit_core PRIVATE SPIKEOUT_GPU)
    else()
        target_compile_definitions(gamerun_jit_core PRIVATE SPIKEOUT_NO_SDL) # (tools/player_report.hpp without SDL)
    endif()

    # The window with the JIT: the game translated behind a "preparing the
    # game" screen on its first start, from the ROM set chosen in the window.
    if(SPIKEOUT_FRONTEND)
        add_executable(spikeout-jit "${diy_window_source}")
        target_link_libraries(spikeout-jit PRIVATE spikeout_jit m3net m3install SDL3::SDL3 SDL3_image::SDL3_image-static minimp3 spikeout_warnings)
        spikeout_window_app(spikeout-jit)
        target_compile_definitions(spikeout-jit PRIVATE SPIKEOUT_JIT)
        if(SPIKEOUT_GPU)
            target_link_libraries(spikeout-jit PRIVATE m3gpu m3ui gamerun_jit_core)
            target_compile_definitions(spikeout-jit PRIVATE SPIKEOUT_TEAMMATES)
            target_compile_definitions(spikeout-jit PRIVATE SPIKEOUT_GPU)
        endif()
    endif()
endif()

if(SPIKEOUT_BUILD_TESTS)
    enable_testing()
    if(SPIKEOUT_TEST_COURSE)
        add_executable(spikeout_christmas_entry_tests tests/test_main.cpp tests/test_christmas_entry_restore.cpp)
        target_include_directories(spikeout_christmas_entry_tests PRIVATE tools)
        target_link_libraries(spikeout_christmas_entry_tests PRIVATE recomp_runtime m3net spikeout_warnings)
        add_test(NAME christmas_entry_restore COMMAND spikeout_christmas_entry_tests)
    endif()
    add_executable(spikeout_diy_room_tests tests/test_diy_room.cpp)
    target_link_libraries(spikeout_diy_room_tests PRIVATE m3net spikeout_warnings)
    add_test(NAME diy_room COMMAND spikeout_diy_room_tests)
    add_executable(spikeout_diy_removal_tests tests/test_main.cpp tests/test_diy_player_removal.cpp)
    target_include_directories(spikeout_diy_removal_tests PRIVATE tools)
    target_link_libraries(spikeout_diy_removal_tests PRIVATE spikeout_warnings)
    add_test(NAME diy_removal COMMAND spikeout_diy_removal_tests)
    add_executable(spikeout_live_controller_tests tests/test_live_controller.cpp)
    target_include_directories(spikeout_live_controller_tests PRIVATE tools)
    target_link_libraries(spikeout_live_controller_tests PRIVATE spikeout_warnings)
    add_test(NAME live_controller COMMAND spikeout_live_controller_tests)
    add_executable(spikeout_live_settings_tests tests/test_live_settings.cpp)
    target_include_directories(spikeout_live_settings_tests PRIVATE tools)
    target_link_libraries(spikeout_live_settings_tests PRIVATE spikeout_warnings)
    add_test(NAME live_settings COMMAND spikeout_live_settings_tests)
    if(TARGET SDL3::SDL3)
        add_executable(spikeout_controller_bindings_tests tests/test_controller_bindings.cpp)
        target_include_directories(spikeout_controller_bindings_tests PRIVATE tools src)
        target_link_libraries(spikeout_controller_bindings_tests PRIVATE SDL3::SDL3 spikeout_warnings)
        add_test(NAME controller_bindings COMMAND spikeout_controller_bindings_tests)
        add_executable(spikeout_diy_pad_load_tests tests/test_diy_pad_load.cpp)
        target_include_directories(spikeout_diy_pad_load_tests PRIVATE tools src)
        target_link_libraries(spikeout_diy_pad_load_tests PRIVATE SDL3::SDL3 spikeout_warnings)
        add_test(NAME diy_pad_load COMMAND spikeout_diy_pad_load_tests)
        if(TARGET m3ui)
            add_executable(spikeout_diy_pad_tests tests/test_diy_pad_bindings.cpp)
            target_include_directories(spikeout_diy_pad_tests PRIVATE tools src)
            target_link_libraries(spikeout_diy_pad_tests PRIVATE m3ui spikeout_warnings)
            add_test(NAME diy_pad_bindings COMMAND spikeout_diy_pad_tests)
            add_executable(spikeout_diy_pad_regression_tests tests/test_diy_pad_regressions.cpp)
            target_include_directories(spikeout_diy_pad_regression_tests PRIVATE tools src)
            target_link_libraries(spikeout_diy_pad_regression_tests PRIVATE m3ui spikeout_warnings)
            add_test(NAME diy_pad_regressions COMMAND spikeout_diy_pad_regression_tests)
            add_executable(spikeout_diy_pad_transition_tests tests/test_diy_pad_transitions.cpp)
            target_include_directories(spikeout_diy_pad_transition_tests PRIVATE tools src)
            target_link_libraries(spikeout_diy_pad_transition_tests PRIVATE m3ui spikeout_warnings)
            add_test(NAME diy_pad_transitions COMMAND spikeout_diy_pad_transition_tests)
            if(TARGET Opus::opus)
                add_executable(spikeout_diy_input_event_tests tests/test_diy_input_events.cpp)
                target_include_directories(spikeout_diy_input_event_tests PRIVATE tools src)
                target_link_libraries(spikeout_diy_input_event_tests PRIVATE m3ui Opus::opus spikeout_warnings)
                add_test(NAME diy_input_events COMMAND spikeout_diy_input_event_tests)
            endif()
            if(TARGET spikeout-jit)
                add_executable(spikeout_diy_pad_game_tests tests/test_diy_pad_game.cpp)
                target_compile_definitions(spikeout_diy_pad_game_tests PRIVATE
                    SPIKEOUT_JIT SPIKEOUT_GPU SPIKEOUT_TEAMMATES SPIKEOUT_DIY_GAME_SOURCE="${diy_window_source}")
                get_target_property(diy_pad_game_libraries spikeout-jit LINK_LIBRARIES)
                target_link_libraries(spikeout_diy_pad_game_tests PRIVATE ${diy_pad_game_libraries})
                spikeout_window_app(spikeout_diy_pad_game_tests)
                add_test(NAME diy_pad_game_input COMMAND spikeout_diy_pad_game_tests)
            endif()
        endif()
    endif()
    if(TARGET SDL3_image::SDL3_image-static)
        add_executable(spikeout_live_art_tests tests/test_live_art.cpp)
        target_include_directories(spikeout_live_art_tests PRIVATE tools)
        target_link_libraries(spikeout_live_art_tests PRIVATE SDL3::SDL3 SDL3_image::SDL3_image-static spikeout_warnings)
        add_test(NAME live_art COMMAND spikeout_live_art_tests)
    endif()
    add_executable(spikeout_tests
        tests/test_main.cpp
        tests/test_appeal_input.cpp
        tests/test_ppc.cpp
        tests/test_runtime.cpp
        tests/test_analysis.cpp
        tests/test_devices.cpp
        tests/test_bot_teammate.cpp
        tests/test_net.cpp
        tests/test_snapshots.cpp
        tests/test_state_load.cpp
        tests/test_delay.cpp
        tests/test_rollback_end.cpp
        tests/test_install.cpp
        tests/test_reports.cpp
        tests/test_network_training.cpp)
    target_link_libraries(spikeout_tests PRIVATE analysis m3runtime m3net m3install spikeout_warnings)
    if(SPIKEOUT_GPU)
        target_sources(spikeout_tests PRIVATE tests/test_gpu.cpp)
        target_link_libraries(spikeout_tests PRIVATE m3gpu)
    endif()
    add_test(NAME spikeout_tests COMMAND spikeout_tests)
    add_executable(spikeout_mikhail_sword_tests tests/test_main.cpp tests/test_mikhail_sword.cpp)
    target_link_libraries(spikeout_mikhail_sword_tests PRIVATE recomp_runtime spikeout_warnings)
    add_test(NAME mikhail_sword COMMAND spikeout_mikhail_sword_tests)
    add_executable(spikeout_diy_entry_art_tests tests/test_main.cpp tests/test_diy_entry_art.cpp)
    target_link_libraries(spikeout_diy_entry_art_tests PRIVATE recomp_runtime spikeout_warnings)
    add_test(NAME diy_entry_art COMMAND spikeout_diy_entry_art_tests)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND AND SPIKEOUT_LOBBY)
        add_executable(spikeout_lobby_recovery_tests tests/test_lobby_recovery.cpp)
        target_link_libraries(spikeout_lobby_recovery_tests PRIVATE m3net spikeout_warnings)
        add_test(NAME lobby_recovery COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/lobby_recovery_fixture.py" $<TARGET_FILE:spikeout_lobby_recovery_tests>)
        set_tests_properties(lobby_recovery PROPERTIES TIMEOUT 90)
    endif()
    if(Python3_Interpreter_FOUND)
        add_test(NAME original_recording_boundary COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/verify-original-recording.py")
        add_executable(spikeout_training_delivery_tests tests/test_training_delivery.cpp)
        target_link_libraries(spikeout_training_delivery_tests PRIVATE m3runtime m3net spikeout_warnings)
        add_test(NAME training_restart_delivery COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/training_delivery_fixture.py" $<TARGET_FILE:spikeout_training_delivery_tests>)
    endif()

    if(TARGET m3ui)
        add_executable(spikeout_voice_menu_tests tests/test_voice_menu.cpp)
        target_include_directories(spikeout_voice_menu_tests PRIVATE tools)
        target_link_libraries(spikeout_voice_menu_tests PRIVATE m3ui RmlUi::RmlUi spikeout_warnings)
        add_test(NAME voice_menu COMMAND spikeout_voice_menu_tests)
        set_tests_properties(voice_menu PROPERTIES SKIP_RETURN_CODE 77)
    endif()
    if(TARGET Opus::opus)
        add_executable(spikeout_voice_transmit_tests tests/test_voice_transmit.cpp)
        target_include_directories(spikeout_voice_transmit_tests PRIVATE tools)
        target_link_libraries(spikeout_voice_transmit_tests PRIVATE Opus::opus spikeout_warnings)
        add_test(NAME voice_transmit COMMAND spikeout_voice_transmit_tests)
        add_executable(spikeout_voice_playback_tests tests/test_voice_playback.cpp)
        target_include_directories(spikeout_voice_playback_tests PRIVATE tools)
        target_link_libraries(spikeout_voice_playback_tests PRIVATE spikeout_warnings)
        add_test(NAME voice_playback COMMAND spikeout_voice_playback_tests)
    endif()

    if(SPIKEOUT_LOBBY AND TARGET CURL::libcurl)
        find_package(Python3 COMPONENTS Interpreter QUIET)
        if(Python3_Interpreter_FOUND)
            add_executable(spikeout_voice_service_tests tests/test_voice_service.cpp src/net/voice_service.cpp)
            target_compile_definitions(spikeout_voice_service_tests PRIVATE SPIKEOUT_VOICE_SERVICE_TESTING)
            target_link_libraries(spikeout_voice_service_tests PRIVATE m3net spikeout_warnings)
            add_test(NAME voice_service_requests COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/voice_service_fixture.py" $<TARGET_FILE:spikeout_voice_service_tests>)
            add_executable(spikeout_voice_account_tests tests/test_voice_account.cpp src/net/voice_service.cpp)
            target_compile_definitions(spikeout_voice_account_tests PRIVATE SPIKEOUT_VOICE_SERVICE_TESTING)
            target_link_libraries(spikeout_voice_account_tests PRIVATE m3net spikeout_warnings)
            add_test(NAME voice_account_persistence COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/voice_service_fixture.py" $<TARGET_FILE:spikeout_voice_account_tests> account)
            add_executable(spikeout_player_social_tests tests/test_player_social.cpp src/net/voice_service.cpp)
            target_compile_definitions(spikeout_player_social_tests PRIVATE SPIKEOUT_VOICE_SERVICE_TESTING)
            target_link_libraries(spikeout_player_social_tests PRIVATE m3net spikeout_warnings)
            add_test(NAME player_social_background COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/voice_service_fixture.py" $<TARGET_FILE:spikeout_player_social_tests> social)
        endif()
    endif()

    # Lifter tests: a small test program is lifted at build time and run.
    add_library(lifter_test_program STATIC tests/lifter/program.cpp)
    target_include_directories(lifter_test_program PUBLIC tests)
    target_link_libraries(lifter_test_program PRIVATE spikeout_warnings)

    add_executable(gen_lifter_tests tests/lifter/gen_lifter_tests.cpp)
    target_link_libraries(gen_lifter_tests PRIVATE lifter_test_program recomp_lifter spikeout_warnings)

    set(lifter_test_cpp ${SPIKEOUT_GENERATED_DIR}/lifter_test.cpp)
    add_custom_command(
        OUTPUT ${lifter_test_cpp}
        COMMAND gen_lifter_tests ${lifter_test_cpp}
        DEPENDS gen_lifter_tests
        COMMENT "Lifting the lifter test program"
        VERBATIM)
    add_executable(lifter_tests tests/test_main.cpp tests/lifter/lifter_tests.cpp ${lifter_test_cpp})
    target_include_directories(lifter_tests PRIVATE tests)
    target_link_libraries(lifter_tests PRIVATE lifter_test_program recomp_runtime spikeout_warnings)
    add_test(NAME lifter_tests COMMAND lifter_tests)

    if(SPIKEOUT_ROM_DIR)
        add_test(NAME boot_rom COMMAND boottest ${SPIKEOUT_ROM_DIR})
    endif()
endif()

# input-lag (Windows): a virtual pad's button to the screen, in any program's
# window (tools/input-lag/README.md). Off by default: it fetches ViGEmClient.
option(SPIKEOUT_INPUT_LAG "Build the input-lag test tool (Windows)" OFF)
if(SPIKEOUT_INPUT_LAG AND WIN32)
    add_subdirectory(tools/input-lag)
endif()
