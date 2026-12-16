#pragma once

#include "http/HttpClient.hpp"

#include <string>

namespace ytdl {

// InnerTube client identities that still hand out plain stream URLs.
enum class InnertubeClient {
    VisionOs,   // VISIONOS: yt-dlp's JS-less default - plain stream URLs, no player script, no PO token
    Android,    // ANDROID
    AndroidVr,  // ANDROID_VR
    Tv          // TVHTML5: no PO token, but needs the player script (sig / n challenges)
};

// Extra data some clients put into the player request.
struct PlayerRequestOptions {
    std::string signature_timestamp;   // "sts" of the player script that will decipher the URLs
    std::string visitor_data;          // VISITOR_DATA from the watch page
};

// All network traffic of the "direct" mode: watch page, InnerTube player
// endpoint and the googlevideo stream download.
class YoutubeClient {
public:
    // User-Agent that googlevideo expects together with URLs obtained through
    // the given client (the URL carries `c=ANDROID` etc. and is checked against it).
    static std::string user_agent_for(InnertubeClient client);
    static std::string browser_user_agent();
    static std::string client_label(InnertubeClient client);

    // Downloads the HTML of a watch page (youtu.be links are redirected).
    std::string download_watch_page(const std::string& url) const;

    // Downloads a player script; `player_path` is e.g. "/s/player/<id>/player_ias_tcl.vflset/en_US/base.js".
    std::string download_player_js(const std::string& player_path) const;

    // Asks the InnerTube player endpoint as `client`; returns the raw player
    // response JSON. Throws when the response has no streamingData.
    std::string fetch_player_json(const std::string& video_id, InnertubeClient client,
                                  const PlayerRequestOptions& options = {}) const;

    // Downloads a stream URL (absolute googlevideo.com link) into memory, in
    // 10 MB chunks (googlevideo rejects a plain GET of the whole file).
    // `user_agent` must match the client that produced the URL. The range is
    // sent as a Range header; if googlevideo answers 403 to that, the same
    // chunk is retried with a `range=` URL parameter.
    http::Response download_stream(const std::string& stream_url, const std::string& user_agent) const;
};

} // namespace ytdl
