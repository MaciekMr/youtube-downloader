cmake_minimum_required(VERSION 3.28)
project(YoutubeDownloader LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    # Sources are UTF-8 (Polish messages); without this MSVC reads them as ANSI.
    add_compile_options(/utf-8)
endif()

set(YTDL_TOOLS_DIR "" CACHE PATH "Folder z yt-dlp.exe, ffmpeg.exe i ffprobe.exe")

include(FetchContent)
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

# QuickJS (quickjs-ng) - runs the yt-dlp-ejs challenge solver in-process.
# Only the library is built (EXCLUDE_FROM_ALL keeps the qjs/qjsc executables out).
set(QJS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(QJS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    quickjs
    URL https://github.com/quickjs-ng/quickjs/archive/refs/tags/v0.18.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(nlohmann_json quickjs)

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

# --- Libraries ---------------------------------------------------------------
# Shared string / shell helpers
add_library(ytdl_util STATIC
    src/util/Text.cpp
    src/util/Shell.cpp
)
target_include_directories(ytdl_util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Embedded JavaScript: QuickJS wrapper + the yt-dlp-ejs solver scripts
include(cmake/EmbedFile.cmake)
set(YTDL_EMBED_DIR "${CMAKE_CURRENT_BINARY_DIR}/embedded")
file(MAKE_DIRECTORY "${YTDL_EMBED_DIR}")
embed_text_file("${CMAKE_CURRENT_SOURCE_DIR}/third_party/yt-dlp-ejs/yt.solver.lib.min.js"
                "${YTDL_EMBED_DIR}/solver_lib.cpp" solver_lib_script)
embed_text_file("${CMAKE_CURRENT_SOURCE_DIR}/third_party/yt-dlp-ejs/yt.solver.core.min.js"
                "${YTDL_EMBED_DIR}/solver_core.cpp" solver_core_script)

add_library(ytdl_js STATIC
    src/js/JsEngine.cpp
    "${YTDL_EMBED_DIR}/solver_lib.cpp"
    "${YTDL_EMBED_DIR}/solver_core.cpp"
)
target_include_directories(ytdl_js PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(ytdl_js PUBLIC qjs)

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
    src/yt-dlp/VideoConverter.cpp
    src/yt-dlp/UrlUtils.cpp
    src/yt-dlp/ChallengeSolver.cpp
    src/yt-dlp/PlayerJsLocator.cpp
    src/yt-dlp/StreamUrlResolver.cpp
    src/yt-dlp/SolverSelfTest.cpp
)
target_include_directories(yt_dlp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/yt-dlp)
target_link_libraries(yt_dlp PUBLIC nlohmann_json::nlohmann_json http_client ytdl_util ytdl_js)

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

# The JS engine recurses deeply while parsing the player script; the default
# 1 MB Windows stack is too small for that.
function(ytdl_enlarge_stack target)
    if(MSVC)
        target_link_options(${target} PRIVATE /STACK:16777216)
    elseif(WIN32)
        target_link_options(${target} PRIVATE -Wl,--stack,16777216)
    endif()
endfunction()
ytdl_enlarge_stack(youtube-downloader)

include(CTest)
if(BUILD_TESTING)
    add_executable(downloader_tests tests/DownloaderTests.cpp)
    target_link_libraries(downloader_tests PRIVATE youtube_downloader)
    add_test(NAME downloader_tests COMMAND downloader_tests)
    ytdl_enlarge_stack(downloader_tests)

    add_executable(ytdl_tests tests/YtDlTests.cpp)
    target_link_libraries(ytdl_tests PRIVATE youtube_downloader)
    add_test(NAME ytdl_tests COMMAND ytdl_tests)
    ytdl_enlarge_stack(ytdl_tests)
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
