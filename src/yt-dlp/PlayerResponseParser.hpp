#pragma once

#include "YtDlTypes.hpp"

#include <string>

namespace ytdl {

// Stateless helpers for the `ytInitialPlayerResponse` document.
class PlayerResponseParser {
public:
    // Extracts the JSON object that follows `marker` in a watch page (the object
    // is a JavaScript assignment, so its end is found by brace counting).
    static std::string extract_json_object(const std::string& html, const std::string& marker);

    // Reads the `videoDetails` section of a player response.
    static VideoInfo parse_video_info(const std::string& player_json);
};

} // namespace ytdl
