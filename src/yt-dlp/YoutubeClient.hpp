#pragma once

#include "http/HttpClient.hpp"

#include <string>

namespace ytdl {

// InnerTube client identities that still hand out plain stream URLs.
enum class InnertubeClient {
    VisionOs,   // VISIONOS (plain sig= URLs; needs visitor data from the watch page)
    Android,    // ANDROID
    AndroidVr   // ANDROID_VR (does not need a PO token)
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

    // VISITOR_DATA out of the watch page's ytcfg.set(...) call (the VISIONOS
    // player request is rejected without it). Throws when absent.
    static std::string visitor_data_from_html(const std::string& watch_page_html);

    // Downloads the HTML of a watch page (youtu.be links are redirected).
    std::string download_watch_page(const std::string& url) const;

    // Asks the InnerTube player endpoint as `client`; returns the raw player
    // response JSON. Throws when the response has no streamingData.
    // `visitor_data` is only used by VISIONOS (X-Goog-Visitor-Id header).
    std::string fetch_player_json(const std::string& video_id, InnertubeClient client,
                                  const std::string& visitor_data = {}) const;

    // Downloads a stream URL (absolute googlevideo.com link) into memory, in
    // 10 MB chunks (googlevideo rejects a plain GET of the whole file).
    // `user_agent` must match the client that produced the URL. The range is
    // sent as a Range header; if googlevideo answers 403 to that, the same
    // chunk is retried with a `range=` URL parameter.
    http::Response download_stream(const std::string& stream_url, const std::string& user_agent) const;
};

} // namespace ytdl
