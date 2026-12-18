#pragma once

#include "AudioConverter.hpp"
#include "ChallengeSolver.hpp"
#include "VideoConverter.hpp"
#include "YoutubeClient.hpp"
#include "YtDlTypes.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ytdl {

// "Direct" mode: talks to YouTube itself (no Invidious, no yt-dlp binary).
// This class only orchestrates the helpers:
//   YoutubeClient          - HTTP traffic
//   PlayerResponseParser   - ytInitialPlayerResponse -> VideoInfo
//   PlayerJsLocator        - player script path, sts, visitor data
//   ChallengeSolver        - yt-dlp-ejs solver running in embedded QuickJS
//   StreamUrlResolver      - applies solved sig / n to a stream URL
//   AudioFormatSelector    - best audio stream of a player response
//   AudioConverter         - ffmpeg conversion
class YtDl {
public:
    explicit YtDl(std::string ffmpeg_path = "ffmpeg");

    VideoInfo extract_info(const std::string& url) const;

    // Best audio format of the first source that has one. The URL is returned
    // as received: its `n` / signature challenges are NOT solved yet.
    AudioFormat get_best_audio_format(const std::string& url) const;

    std::string download_audio(const std::string& url, const std::string& output_dir) const;
    DownloadedVideo download_video(const std::string& url, const std::string& output_dir,
                                   std::optional<int> max_height = std::nullopt) const;

    // Resolve direct, ad-free stream URLs for a video (no downloading).
    // Tries the same sources as download_video and returns the first source
    // whose video format has audio. Throws if none succeeds.
    PlayableStreams resolve_playable_streams(const std::string& video_url) const;
    std::string convert_audio(const std::string& input_path,
                              const std::string& output_path,
                              const std::string& format,
                              const std::string& bitrate) const;
    std::string convert_video(const std::string& video_path, const std::string& audio_path,
                              const std::string& output_path,
                              const std::string& audio_bitrate) const;

private:
    // A place a player response can come from, tried in order.
    struct PlayerSource {
        std::string label;
        std::string user_agent;                       // must match the client that made the URLs
        std::function<std::string()> load_json;
        // Filled by load_json when the client's URLs must be deciphered with a player script.
        std::shared_ptr<std::string> player_js;
    };

    struct WatchPage {
        std::string html;
        std::string player_json;   // ytInitialPlayerResponse
    };

    WatchPage load_watch_page(const std::string& url) const;

    std::vector<PlayerSource> player_sources(const WatchPage& page, const std::string& video_id) const;

    // `n` / signature challenges -> final stream URL.
    std::string finalize_stream_url(const StreamFormat& format, const PlayerSource& source) const;

    YoutubeClient client_;
    AudioConverter converter_;
    VideoConverter video_converter_;
    ChallengeSolver solver_;
};

} // namespace ytdl
