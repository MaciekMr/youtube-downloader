#pragma once

#include "YtDlTypes.hpp"

#include <functional>
#include <string>

namespace ytdl {

// Picks the highest-bitrate audio stream that has a usable URL.
class AudioFormatSelector {
public:
    // `player_json` is a player response (from the watch page or InnerTube).
    // `decipher` (optional) turns a raw `s=` signature from a cipher into a
    // usable one. Throws std::runtime_error when no audio format with a URL
    // is present.
    static AudioFormat select_best(
        const std::string& player_json,
        const std::function<std::string(const std::string&)>& decipher = {});
};

} // namespace ytdl
