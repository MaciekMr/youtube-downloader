cmake_minimum_required(VERSION 3.21)
project(YoutubeDownloader LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(MSVC)
    # Sources are UTF-8 (Polish messages); without this MSVC reads them as ANSI.
    add_compile_options(/utf-8)
endif()

set(YTDL_TOOLS_DIR "" CACHE PATH "Folder z yt-dlp.exe, ffmpeg.exe i ffprobe.exe")

include(FetchContent)
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)
FetchContent_MakeAvailable(nlohmann_json)

# --- Boost (header-only: Beast + Asio) ---------------------------------------
if(WIN32)
    set(BOOST_ROOT "E:/temp/boost" CACHE PATH "Boost root directory")
    set(OPENSSL_ROOT_DIR "E:/temp/openssl" CACHE PATH "OpenSSL root directory")
else()
    set(BOOST_ROOT "" CACHE PATH "Boost root directory (optional)")
endif()

# Accepts both an install tree (<root>/include/boost) and a source tree (<root>/boost).
find_path(YTDL_BOOST_INCLUDE_DIR boost/beast.hpp
    HINTS "${BOOST_ROOT}/include" "${BOOST_ROOT}"
    NO_CACHE
)
if(NOT YTDL_BOOST_INCLUDE_DIR)
    message(FATAL_ERROR "Nie znaleziono boost/beast.hpp. Ustaw -DBOOST_ROOT=<folder z Boost>.")
endif()

add_library(ytdl_boost INTERFACE)
target_include_directories(ytdl_boost SYSTEM INTERFACE "${YTDL_BOOST_INCLUDE_DIR}")
if(WIN32)
    target_compile_definitions(ytdl_boost INTERFACE _WIN32_WINNT=0x0A00)
    target_link_libraries(ytdl_boost INTERFACE ws2_32 mswsock)
endif()

# --- OpenSSL -----------------------------------------------------------------
set(OPENSSL_USE_STATIC_LIBS OFF)
find_package(OpenSSL REQUIRED)

# --- QuickJS (vendored, third_party/quickjs) ---------------------------------
# Minimal core set: quickjs.c + cutils/dtoa/libregexp/libunicode.
# CONFIG_VERSION must match the vendored VERSION file.
add_library(quickjs STATIC
    third_party/quickjs/quickjs.c
    third_party/quickjs/cutils.c
    third_party/quickjs/dtoa.c
    third_party/quickjs/libregexp.c
    third_party/quickjs/libunicode.c
)
# quickjs.h is the only header the yt_dlp sources need; keep it PRIVATE-ish
# via a dedicated interface so the vendored directory does not leak onto the
# include path of every consumer (it once shadowed the standard <version>).
target_include_directories(quickjs PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/quickjs)
target_compile_definitions(quickjs PRIVATE
    _CRT_SECURE_NO_WARNINGS
    # quickjs.h interpolates CONFIG_VERSION into the version string; it must
    # match the vendored VERSION file.
    CONFIG_VERSION="2026-06-04"
)

# --- Libraries ---------------------------------------------------------------
# Shared string / shell helpers
add_library(ytdl_util STATIC
    src/util/Text.cpp
    src/util/Shell.cpp
)
target_include_directories(ytdl_util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

# HTTPS client (Boost.Beast + OpenSSL)
add_library(http_client STATIC
    src/http/HttpClient.cpp
)
target_include_directories(http_client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(http_client
    PUBLIC OpenSSL::SSL OpenSSL::Crypto
    PRIVATE ytdl_boost
)

# "direct" mode: own YouTube client
add_library(yt_dlp STATIC
    src/yt-dlp/YtDl.cpp
    src/yt-dlp/YoutubeClient.cpp
    src/yt-dlp/PlayerResponseParser.cpp
    src/yt-dlp/AudioFormatSelector.cpp
    src/yt-dlp/AudioConverter.cpp
    src/yt-dlp/UrlUtils.cpp
    src/yt-dlp/JsEngine.cpp
    src/yt-dlp/SigDecipher.cpp
)
target_include_directories(yt_dlp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/yt-dlp)
target_link_libraries(yt_dlp PUBLIC nlohmann_json::nlohmann_json http_client ytdl_util PRIVATE quickjs)

# Invidious / yt-dlp modes
add_library(youtube_downloader STATIC
    src/Downloader.cpp
)
target_include_directories(youtube_downloader PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(youtube_downloader PUBLIC nlohmann_json::nlohmann_json http_client yt_dlp ytdl_util)

add_executable(youtube-downloader src/main.cpp)
target_link_libraries(youtube-downloader PRIVATE youtube_downloader)

if(YTDL_TOOLS_DIR)
    if(NOT IS_DIRECTORY "${YTDL_TOOLS_DIR}")
        message(FATAL_ERROR "YTDL_TOOLS_DIR nie wskazuje na folder: ${YTDL_TOOLS_DIR}")
    endif()
    add_custom_command(TARGET youtube-downloader POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${YTDL_TOOLS_DIR}"
            "$<TARGET_FILE_DIR:youtube-downloader>"
    )
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(downloader_tests tests/DownloaderTests.cpp)
    target_link_libraries(downloader_tests PRIVATE youtube_downloader)
    add_test(NAME downloader_tests COMMAND downloader_tests)

    add_executable(ytdl_tests tests/YtDlTests.cpp)
    target_link_libraries(ytdl_tests PRIVATE youtube_downloader)
    add_test(NAME ytdl_tests COMMAND ytdl_tests)
endif()

# Copy the OpenSSL runtime DLLs next to the executables (Windows only).
# The file names carry the major version (libcrypto-3-x64.dll, libcrypto-4-x64.dll, ...),
# so they are globbed instead of hard-coded.
if(WIN32)
    file(GLOB YTDL_OPENSSL_DLLS
        "${OPENSSL_ROOT_DIR}/bin/libcrypto-*.dll"
        "${OPENSSL_ROOT_DIR}/bin/libssl-*.dll"
    )
    if(YTDL_OPENSSL_DLLS)
        foreach(open_ssl_target youtube-downloader downloader_tests ytdl_tests)
            if(TARGET ${open_ssl_target})
                add_custom_command(TARGET ${open_ssl_target} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        ${YTDL_OPENSSL_DLLS}
                        $<TARGET_FILE_DIR:${open_ssl_target}>
                )
            endif()
        endforeach()
    else()
        message(WARNING "Nie znaleziono DLL-i OpenSSL w ${OPENSSL_ROOT_DIR}/bin - skopiuj je obok .exe recznie.")
    endif()
endif()
