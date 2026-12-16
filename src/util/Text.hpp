#pragma once

#include <filesystem>
#include <string>

namespace ytdl::util {

std::filesystem::path path_from_utf8(const std::string& value);
std::string path_to_utf8(const std::filesystem::path& value);

// Replaces characters that are illegal in Windows file names with '_'
// and strips trailing dots/spaces. Never returns an empty string.
std::string sanitize_filename(const std::string& name);

// "192" -> "192k"; values that already carry a suffix are returned unchanged.
std::string normalize_bitrate(std::string bitrate);

// Extracts the 11-character video id from watch / youtu.be / embed / shorts /
// live URLs. Throws std::runtime_error when no id can be found.
std::string extract_video_id(const std::string& youtube_url);

} // namespace ytdl::util
