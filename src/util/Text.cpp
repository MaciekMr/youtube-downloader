#include "util/Text.hpp"

#include <cctype>
#include <regex>
#include <stdexcept>

namespace ytdl::util {

std::filesystem::path path_from_utf8(const std::string& value) {
    std::u8string encoded;
    encoded.reserve(value.size());
    for (const unsigned char ch : value) {
        encoded.push_back(static_cast<char8_t>(ch));
    }
    return std::filesystem::path(encoded);
}

std::string path_to_utf8(const std::filesystem::path& value) {
    const std::u8string encoded = value.u8string();
    std::string result;
    result.reserve(encoded.size());
    for (const char8_t ch : encoded) {
        result.push_back(static_cast<char>(ch));
    }
    return result;
}

std::string sanitize_filename(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (const unsigned char ch : name) {
        if (ch < 32 || std::string("<>:\"/\\|?*").find(static_cast<char>(ch)) != std::string::npos) {
            out.push_back('_');
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }

    while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
    if (out.empty()) out = "track";
    return out;
}

std::string normalize_bitrate(std::string bitrate) {
    if (!bitrate.empty() && std::isdigit(static_cast<unsigned char>(bitrate.back()))) {
        bitrate += "k";
    }
    return bitrate;
}

std::string extract_video_id(const std::string& youtube_url) {
    static const std::regex id_regex(
        R"((?:youtu\.be/|youtube\.com/(?:watch\?(?:.*&)?v=|embed/|shorts/|live/))([A-Za-z0-9_-]{11}))");
    std::smatch match;
    if (std::regex_search(youtube_url, match, id_regex)) return match[1].str();

    const std::string watch_marker = "v=";
    auto pos = youtube_url.find(watch_marker);
    if (pos != std::string::npos) {
        pos += watch_marker.size();
        const auto end = youtube_url.find_first_of("&#", pos);
        return youtube_url.substr(pos, end == std::string::npos ? 11 : end - pos).substr(0, 11);
    }

    throw std::runtime_error("Nie znaleziono 11-znakowego identyfikatora YouTube");
}

} // namespace ytdl::util
