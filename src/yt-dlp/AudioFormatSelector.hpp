#pragma once

#include "YtDlTypes.hpp"

#include <optional>
#include <string>

namespace ytdl {

// Picks the highest-bitrate audio stream that has a usable URL.
class AudioFormatSelector {
public:
    // `player_json` is a player response (from the watch page or InnerTube).
    // Throws std::runtime_error when no audio format with a URL is present.
    static AudioFormat select_best(const std::string& player_json);

    // Selects the best video stream, respecting an optional maximum height.
    // If no stream is at or below the requested height, the lowest available
    // stream is returned.
    static VideoFormat select_best_video(const std::string& player_json,
                                         std::optional<int> max_height = std::nullopt);

    // Selects the best video stream that already contains audio (a muxed,
    // progressive format), so a single stream plays video and sound. Empty
    // when the player response only offers video-only + audio pairs.
    static std::optional<VideoFormat> select_best_muxed(const std::string& player_json);
};

} // namespace ytdl
