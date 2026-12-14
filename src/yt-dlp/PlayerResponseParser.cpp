#include "PlayerResponseParser.hpp"

#include "JsonUtils.hpp"

#include <stdexcept>

namespace ytdl {

using json = nlohmann::json;

std::string PlayerResponseParser::extract_json_object(const std::string& html, const std::string& marker) {
    const auto marker_pos = html.find(marker);
    if (marker_pos == std::string::npos) {
        throw std::runtime_error("Nie znaleziono " + marker + " w HTML");
    }

    const auto start = html.find('{', marker_pos);
    if (start == std::string::npos) {
        throw std::runtime_error("Nie znaleziono JSON po " + marker);
    }

    int depth = 0;
    bool in_string = false;
    bool escaped = false;

    for (size_t i = start; i < html.size(); ++i) {
        const char c = html[i];

        if (escaped) {
            escaped = false;
        } else if (c == '\\') {
            escaped = true;
        } else if (c == '"') {
            in_string = !in_string;
        } else if (!in_string) {
            if (c == '{') {
                ++depth;
            } else if (c == '}' && --depth == 0) {
                return html.substr(start, i + 1 - start);
            }
        }
    }

    throw std::runtime_error("Nie znaleziono zakonczenia JSON po " + marker);
}

VideoInfo PlayerResponseParser::parse_video_info(const std::string& player_json) {
    json data;
    try {
        data = json::parse(player_json);
    } catch (const json::exception& e) {
        throw std::runtime_error(std::string("Błąd parsowania JSON: ") + e.what());
    }

    const auto details_it = data.find("videoDetails");
    if (details_it == data.end() || !details_it->is_object()) {
        throw std::runtime_error("Brak videoDetails w ytInitialPlayerResponse");
    }
    const json& details = *details_it;

    VideoInfo info;
    info.id = json_util::get_string(details, "videoId");
    info.title = json_util::get_string(details, "title");
    info.author = json_util::get_string(details, "author");
    info.authorId = json_util::get_string(details, "channelId");
    info.lengthSeconds = json_util::get_int(details, "lengthSeconds").value_or(0);

    if (info.id.empty()) {
        throw std::runtime_error("Nie znaleziono identyfikatora wideo w ytInitialPlayerResponse");
    }
    return info;
}

} // namespace ytdl
