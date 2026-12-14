#pragma once

#include "AudioConverter.hpp"
#include "YoutubeClient.hpp"
#include "YtDlTypes.hpp"

#include <functional>
#include <string>
#include <vector>

namespace ytdl {

// "Direct" mode: talks to YouTube itself (no Invidious, no yt-dlp binary).
// This class only orchestrates the helpers:
//   YoutubeClient          - HTTP traffic
//   PlayerResponseParser   - ytInitialPlayerResponse -> VideoInfo
//   AudioFormatSelector    - best audio stream of a player response
//   AudioConverter         - ffmpeg conversion
class YtDl {
public:
    explicit YtDl(std::string ffmpeg_path = "ffmpeg");

    VideoInfo extract_info(const std::string& url) const;
    AudioFormat get_best_audio_format(const std::string& url) const;
    std::string download_audio(const std::string& url, const std::string& output_dir) const;
    std::string convert_audio(const std::string& input_path,
                              const std::string& output_path,
                              const std::string& format,
                              const std::string& bitrate) const;

private:
    // A place a player response can come from, tried in order. VISIONOS gives
    // plain sig= URLs; the watch page is SABR-only these days (no stream
    // URLs), so the Android clients follow as fallbacks.
    struct PlayerSource {
        std::string label;
        std::string user_agent;                     // must match the client that made the URLs
        std::function<std::string()> load_json;
    };

    // Watch page -> ytInitialPlayerResponse JSON.
    std::string load_player_json(const std::string& url) const;

    std::vector<PlayerSource> player_sources(const std::string& watch_page_json,
                                             const std::string& watch_page_html,
                                             const std::string& video_id) const;

    YoutubeClient client_;
    AudioConverter converter_;
};

} // namespace ytdl
