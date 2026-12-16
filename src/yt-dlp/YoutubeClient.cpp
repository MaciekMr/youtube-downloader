#include "YoutubeClient.hpp"

#include "util/Log.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <regex>
#include <stdexcept>

namespace ytdl {

using json = nlohmann::json;

namespace {

constexpr const char* kBrowserUserAgent =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";

constexpr const char* kAndroidUserAgent =
    "com.google.android.youtube/20.10.38 (Linux; U; Android 11) gzip";

constexpr const char* kTvUserAgent =
    "Mozilla/5.0 (ChromiumStylePlatform) Cobalt/25.lts.30.1034943-gold (unlike Gecko), Unknown_TV_Unknown_0/Unknown (Unknown, Unknown)";

// yt-dlp's VISIONOS client (yt_dlp/extractor/youtube/_base.py, INNERTUBE_CLIENTS['visionos']).
constexpr const char* kVisionOsUserAgent =
    "Mozilla/5.0 (Macintosh; Intel Mac OS X 15_7_3) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 Safari/605.1.15";
constexpr const char* kVisionOsClientVersion = "1.02";

constexpr const char* kTvClientVersion = "7.20260707.07.00";
constexpr const char* kAndroidVrClientVersion = "1.65.10";

constexpr const char* kAndroidVrUserAgent =
    "com.google.android.apps.youtube.vr.oculus/1.65.10 (Linux; U; Android 12L; eureka-user Build/SQ3A.220605.009.A1) gzip";

// Size of the stream from the `clen=` query parameter of a googlevideo URL
// (0 when absent).
std::size_t content_length_from_url(const std::string& url) {
    static const std::regex clen_regex(R"([?&]clen=(\d+))");
    std::smatch match;
    if (std::regex_search(url, match, clen_regex)) {
        try {
            return static_cast<std::size_t>(std::stoull(match[1].str()));
        } catch (...) {
        }
    }
    return 0;
}

json client_context(InnertubeClient client, const PlayerRequestOptions& options) {
    json c;
    c["hl"] = "en";
    switch (client) {
    case InnertubeClient::VisionOs:
        c["clientName"] = "VISIONOS";
        c["clientVersion"] = kVisionOsClientVersion;
        c["deviceMake"] = "Apple";
        c["deviceModel"] = "RealityDevice17,1";
        c["osName"] = "visionOS";
        c["osVersion"] = "26.5.23O471";
        break;
    case InnertubeClient::AndroidVr:
        c["clientName"] = "ANDROID_VR";
        c["clientVersion"] = kAndroidVrClientVersion;
        c["deviceMake"] = "Oculus";
        c["deviceModel"] = "Quest 3";
        c["androidSdkVersion"] = 32;
        c["osName"] = "Android";
        c["osVersion"] = "12L";
        break;
    case InnertubeClient::Tv:
        c["clientName"] = "TVHTML5";
        c["clientVersion"] = kTvClientVersion;
        c["timeZone"] = "UTC";
        c["utcOffsetMinutes"] = 0;
        break;
    case InnertubeClient::Android:
    default:
        c["clientName"] = "ANDROID";
        c["clientVersion"] = "20.10.38";
        c["androidSdkVersion"] = 30;
        break;
    }
    c["userAgent"] = YoutubeClient::user_agent_for(client);
    if (!options.visitor_data.empty()) c["visitorData"] = options.visitor_data;
    return c;
}

// Numeric id YouTube expects in X-YouTube-Client-Name (0 = do not send the header).
int client_header_id(InnertubeClient client) {
    switch (client) {
    case InnertubeClient::VisionOs: return 101;
    case InnertubeClient::AndroidVr: return 28;
    case InnertubeClient::Tv: return 7;
    default: return 0;
    }
}

const char* client_header_version(InnertubeClient client) {
    switch (client) {
    case InnertubeClient::VisionOs: return kVisionOsClientVersion;
    case InnertubeClient::Tv: return kTvClientVersion;
    default: return kAndroidVrClientVersion;
    }
}

} // namespace

std::string YoutubeClient::user_agent_for(InnertubeClient client) {
    switch (client) {
    case InnertubeClient::VisionOs: return kVisionOsUserAgent;
    case InnertubeClient::AndroidVr: return kAndroidVrUserAgent;
    case InnertubeClient::Tv: return kTvUserAgent;
    default: return kAndroidUserAgent;
    }
}

std::string YoutubeClient::browser_user_agent() { return kBrowserUserAgent; }

std::string YoutubeClient::client_label(InnertubeClient client) {
    switch (client) {
    case InnertubeClient::VisionOs: return "InnerTube VISIONOS";
    case InnertubeClient::AndroidVr: return "InnerTube ANDROID_VR";
    case InnertubeClient::Tv: return "InnerTube TV";
    default: return "InnerTube ANDROID";
    }
}

std::string YoutubeClient::download_watch_page(const std::string& url) const {
    // The URL may be absolute - resolve host/port/path so the request carries
    // the correct Host header.
    http::UrlHostPath parts;
    std::string target = url;
    if (http::split_absolute_url(url, parts)) {
        target = parts.path;
    } else {
        parts.host = "www.youtube.com";
        parts.port = 443;
    }

    http::Request request;
    request.host = parts.host;
    request.port = parts.port;
    request.target = target;
    request.follow_location = true;
    request.connect_timeout_seconds = 15;
    request.read_timeout_seconds = 30;
    request.headers = {
        {"User-Agent", kBrowserUserAgent},
        {"Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,image/webp,*/*;q=0.8"},
        {"Accept-Language", "en-US,en;q=0.5"},
        {"Accept-Encoding", "identity"},
        {"DNT", "1"},
        {"Upgrade-Insecure-Requests", "1"},
        // Consent cookies keep EU IPs out of the consent interstitial.
        {"Cookie", "CONSENT=YES+cb.20240101-00-p0.en+FX+000; SOCS=CAI"}
    };

    try {
        return http::https_request(request).body;
    } catch (const std::exception& ex) {
        throw std::runtime_error("Blad polaczenia z YouTube: " + std::string(ex.what()));
    }
}

std::string YoutubeClient::download_player_js(const std::string& player_path) const {
    if (player_path.empty() || player_path[0] != '/') {
        throw std::runtime_error("Niepoprawna sciezka odtwarzacza: " + player_path);
    }

    http::Request request;
    request.host = "www.youtube.com";
    request.port = 443;
    request.target = player_path;
    request.follow_location = true;
    request.connect_timeout_seconds = 15;
    request.read_timeout_seconds = 60;
    request.headers = {
        {"User-Agent", kBrowserUserAgent},
        {"Accept", "*/*"},
        {"Accept-Encoding", "identity"},
        {"Referer", "https://www.youtube.com/"}
    };

    try {
        return http::https_request(request).body;
    } catch (const std::exception& ex) {
        throw std::runtime_error("Blad pobierania odtwarzacza " + player_path + ": " + ex.what());
    }
}

// InnerTube player endpoint with an app-client context. These clients still
// serve plain `url` fields, while the watch page (WEB client) now serves
// SABR-only formats without any URL.
std::string YoutubeClient::fetch_player_json(const std::string& video_id, InnertubeClient client,
                                             const PlayerRequestOptions& options) const {
    json body;
    body["context"]["client"] = client_context(client, options);
    body["videoId"] = video_id;
    if (client != InnertubeClient::Android) {
        // Same extras yt-dlp sends for the clients that need them.
        json content_context;
        content_context["html5Preference"] = "HTML5_PREF_WANTS";
        if (!options.signature_timestamp.empty()) {
            content_context["signatureTimestamp"] = std::stoi(options.signature_timestamp);
        }
        body["playbackContext"]["contentPlaybackContext"] = content_context;
        body["contentCheckOk"] = true;
        body["racyCheckOk"] = true;
    }

    http::Request request;
    request.host = "www.youtube.com";
    request.port = 443;
    request.method = "POST";
    request.target = "/youtubei/v1/player?prettyPrint=false";
    request.body = body.dump();
    request.follow_location = false;
    request.connect_timeout_seconds = 15;
    request.read_timeout_seconds = 30;
    request.headers = {
        {"User-Agent", user_agent_for(client)},
        {"Content-Type", "application/json"},
        {"Accept", "application/json"}
    };
    if (const int header_id = client_header_id(client); header_id != 0) {
        request.headers.push_back({"X-YouTube-Client-Name", std::to_string(header_id)});
        request.headers.push_back({"X-YouTube-Client-Version", client_header_version(client)});
    }
    if (client == InnertubeClient::Tv || client == InnertubeClient::VisionOs) {
        request.headers.push_back({"Origin", "https://www.youtube.com"});
    }
    if (!options.visitor_data.empty()) {
        request.headers.push_back({"X-Goog-Visitor-Id", options.visitor_data});
    }

    const std::string label = client_label(client);

    http::Response response;
    try {
        response = http::https_request(request);
    } catch (const std::exception& ex) {
        throw std::runtime_error("Blad " + label + ": " + std::string(ex.what()));
    }

    json data;
    try {
        data = json::parse(response.body);
    } catch (const json::exception& ex) {
        throw std::runtime_error("Blad " + label + ": niepoprawny JSON: " + ex.what());
    }

    // Surface playability errors (age gate, private video, ...).
    const auto playability = data.find("playabilityStatus");
    if (playability != data.end() && playability->is_object()) {
        const std::string status = playability->value("status", "UNKNOWN");
        if (status != "OK" && status != "UNPLAYABLE") {
            std::string reason = "UNKNOWN";
            const auto reason_it = playability->find("reason");
            if (reason_it != playability->end() && reason_it->is_string()) {
                reason = reason_it->get<std::string>();
            }
            util::debug_log(label + " playability: " + status + " - " + reason);
        }
    }

    if (!data.contains("streamingData")) {
        throw std::runtime_error(label + ": brak streamingData dla wideo " + video_id);
    }

    return response.body;
}

http::Response YoutubeClient::download_stream(const std::string& stream_url,
                                              const std::string& user_agent) const {
    // Resolve the stream URL against its own host (googlevideo.com) -
    // the request target is sent verbatim and Host must come from the stream host.
    http::UrlHostPath stream;
    if (!http::split_absolute_url(stream_url, stream)) {
        throw std::runtime_error("Nie udalo sie sparsowac URL strumienia audio");
    }

    // googlevideo answers 403 to a plain GET of the whole file (the URL carries
    // `rqh=1`, i.e. a range is required), so the stream is fetched in chunks -
    // the same way yt-dlp does it.
    constexpr std::size_t kChunkSize = 10 * 1024 * 1024;
    const std::size_t total_size = content_length_from_url(stream_url);

    enum class RangeMode { Header, UrlParameter };
    RangeMode mode = RangeMode::Header;
    bool mode_confirmed = false;   // set after the first successful chunk

    http::Response result;
    if (total_size > 0) result.body.reserve(total_size);

    util::debug_log("pobieranie z " + stream.host);

    std::size_t offset = 0;
    for (;;) {
        std::size_t last = offset + kChunkSize - 1;
        if (total_size > 0 && last >= total_size) last = total_size - 1;
        const std::size_t requested = last - offset + 1;
        const std::string range = std::to_string(offset) + "-" + std::to_string(last);

        http::Request request;
        request.host = stream.host;
        request.port = stream.port;
        request.target = stream.path;
        request.follow_location = true;
        request.connect_timeout_seconds = 15;
        request.read_timeout_seconds = 60;
        request.accepted_status = {200, 206, 403, 416};
        request.headers = {{"User-Agent", user_agent}};
        if (user_agent == kBrowserUserAgent) request.headers.push_back({"Referer", "https://www.youtube.com/"});

        if (mode == RangeMode::Header) {
            request.headers.push_back({"Range", "bytes=" + range});
        } else {
            request.target += (request.target.find('?') == std::string::npos ? "?" : "&") + std::string("range=") + range;
        }

        http::Response chunk = http::https_request(request);

        if (chunk.status == 403) {
            if (!mode_confirmed && mode == RangeMode::Header) {
                util::debug_log("HTTP 403 przy Range w naglowku, proba z range= w URL");
                mode = RangeMode::UrlParameter;
                continue;
            }
            util::debug_log("HTTP 403 naglowki odpowiedzi:\n" + chunk.headers);
            throw std::runtime_error("HTTP 403 (googlevideo odrzucil zadanie)");
        }
        if (chunk.status == 416) {          // range starts past the end of the file
            if (offset == 0) throw std::runtime_error("HTTP 416");
            break;
        }
        if (chunk.status == 200) {          // server ignored the range and sent the whole file
            if (offset != 0) throw std::runtime_error("Serwer zignorowal zakres w srodku pobierania");
            result.status = 200;
            result.body = std::move(chunk.body);
            return result;
        }

        mode_confirmed = true;
        result.status = chunk.status;
        offset += chunk.body.size();
        result.body += chunk.body;
        util::debug_log("pobrano " + std::to_string(offset / 1024) + " KB"
                        + (total_size > 0 ? " z " + std::to_string(total_size / 1024) + " KB" : ""));

        // A short (or empty) chunk, or reaching the known size, means end of file.
        if (chunk.body.size() < requested) break;
        if (total_size > 0 && offset >= total_size) break;
    }
    return result;
}

} // namespace ytdl
