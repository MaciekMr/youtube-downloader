#pragma once

#include <string_view>

namespace ytdl::embedded {

// yt-dlp-ejs solver scripts, embedded at build time (see cmake/EmbedFile.cmake).
std::string_view solver_lib_script();
std::string_view solver_core_script();

} // namespace ytdl::embedded
