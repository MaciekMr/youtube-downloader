#include "YtDl.hpp"

#include "AudioFormatSelector.hpp"
#include "PlayerResponseParser.hpp"
#include "SigDecipher.hpp"
#include "util/Log.hpp"
#include "util/Text.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace ytdl {

using util::debug_log;

namespace {

constexpr const char* kPlayerResponseMarker = "ytInitialPlayerResponse";

} // namespace

YtDl::YtDl(std::string ffmpeg_path) : converter_(std::move(ffmpeg_path)) {}

std::string YtDl::load_player_json(const std::string& url) const {
    const std::string html = client_.download_watch_page(url);
    std::string player_json = PlayerResponseParser::extract_json_object(html, kPlayerResponseMarker);
    debug_log("JSON length: " + std::to_string(player_json.length()));
    return player_json;
}

// Watch page HTML plus the ytInitialPlayerResponse JSON out of it. Both are
// needed: the HTML for VISITOR_DATA and base.js, the JSON as the first source.
namespace {
struct WatchPage {
    std::string html;
    std::string player_json;
    std::string video_id;
};
} // namespace

static WatchPage fetch_watch_page(const YoutubeClient& client, const std::string& url) {
    WatchPage page;
    page.html = client.download_watch_page(url);
    page.player_json = PlayerResponseParser::extract_json_object(page.html, kPlayerResponseMarker);
    debug_log("JSON length: " + std::to_string(page.player_json.length()));
    try {
        page.video_id = PlayerResponseParser::parse_video_info(page.player_json).id;
    } catch (const std::exception& e) {
        debug_log(std::string("WARN: no videoDetails: ") + e.what());
    }
    return page;
}

// Deciphers cipher `s=` signatures lazily (base.js is downloaded only when a
// cipher actually shows up). Failures propagate - stream_url_from_cipher then
// falls back to the raw signature.
static std::function<std::string(const std::string&)> make_decipher(const YoutubeClient& client,
                                                                    const std::string& watch_html) {
    auto decipher = std::make_shared<SigDecipher>(client, watch_html);
    return [decipher](const std::string& signature) {
        decipher->ensure_ready();
        return decipher->decipher(signature);
    };
}

std::vector<YtDl::PlayerSource> YtDl::player_sources(const std::string& watch_page_json,
                                                     const std::string& watch_page_html,
                                                     const std::string& video_id) const {
    std::vector<PlayerSource> sources;

    // VISIONOS first - it serves plain sig= URLs that googlevideo accepts
    // without a PO token. Needs VISITOR_DATA from the watch page.
    try {
        const std::string visitor_data = YoutubeClient::visitor_data_from_html(watch_page_html);
        sources.push_back({YoutubeClient::client_label(InnertubeClient::VisionOs),
                           YoutubeClient::user_agent_for(InnertubeClient::VisionOs),
                           [this, video_id, visitor_data] {
                               return client_.fetch_player_json(video_id, InnertubeClient::VisionOs, visitor_data);
                           }});
    } catch (const std::exception& e) {
        debug_log(std::string("VISIONOS: pominiety (") + e.what() + ")");
    }

    sources.push_back({"strona wideo", YoutubeClient::browser_user_agent(),
                       [watch_page_json] { return watch_page_json; }});

    for (const InnertubeClient client : {InnertubeClient::Android, InnertubeClient::AndroidVr}) {
        sources.push_back({YoutubeClient::client_label(client), YoutubeClient::user_agent_for(client),
                           [this, video_id, client] { return client_.fetch_player_json(video_id, client); }});
    }
    return sources;
}

VideoInfo YtDl::extract_info(const std::string& url) const {
    return PlayerResponseParser::parse_video_info(load_player_json(url));
}

AudioFormat YtDl::get_best_audio_format(const std::string& url) const {
    const WatchPage page = fetch_watch_page(client_, url);
    const auto decipher = make_decipher(client_, page.html);

    std::string last_error = "brak zrodel";
    for (const PlayerSource& source : player_sources(page.player_json, page.html, page.video_id)) {
        try {
            return AudioFormatSelector::select_best(source.load_json(), decipher);
        } catch (const std::exception& e) {
            last_error = e.what();
            debug_log(source.label + ": " + last_error);
        }
    }
    throw std::runtime_error("Nie znaleziono formatu audio: " + last_error);
}

std::string YtDl::download_audio(const std::string& url, const std::string& output_dir) const {
    const WatchPage page = fetch_watch_page(client_, url);
    const VideoInfo info = PlayerResponseParser::parse_video_info(page.player_json);
    const auto decipher = make_decipher(client_, page.html);

    // Try each source until one yields a stream that can actually be downloaded.
    http::Response response;
    bool downloaded = false;
    std::string last_error = "brak zrodel";
    for (const PlayerSource& source : player_sources(page.player_json, page.html, info.id)) {
        try {
            const AudioFormat format = AudioFormatSelector::select_best(source.load_json(), decipher);
            debug_log(source.label + ": itag " + format.itag + ", " + format.mimeType);
            debug_log("stream URL: " + format.url);
            debug_log("pobieram audio...");
            response = client_.download_stream(format.url, source.user_agent);
            downloaded = true;
            break;
        } catch (const std::exception& e) {
            last_error = e.what();
            debug_log(source.label + ": " + last_error);
        }
    }
    if (!downloaded) {
        throw std::runtime_error("Pobieranie audio nieudane (" + last_error + ")");
    }
    debug_log("pobrano " + std::to_string(response.body.size()) + " bajtow (HTTP " + std::to_string(response.status) + ")");

    std::filesystem::create_directories(output_dir);
    const std::string filename = util::sanitize_filename(info.title);
    const std::string output_path = (std::filesystem::path(output_dir) / (filename + ".webm")).string();

    std::ofstream file(output_path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Nie mozna utworzyc pliku: " + output_path);
    }
    file.write(response.body.data(), static_cast<std::streamsize>(response.body.size()));
    file.close();

    return output_path;
}

std::string YtDl::convert_audio(const std::string& input_path,
                                const std::string& output_path,
                                const std::string& format,
                                const std::string& bitrate) const {
    return converter_.convert(input_path, output_path, format, bitrate);
}

} // namespace ytdl
