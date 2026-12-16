#include "YtDl.hpp"

#include "AudioFormatSelector.hpp"
#include "PlayerJsLocator.hpp"
#include "PlayerResponseParser.hpp"
#include "StreamUrlResolver.hpp"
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

YtDl::WatchPage YtDl::load_watch_page(const std::string& url) const {
    WatchPage page;
    page.html = client_.download_watch_page(url);
    page.player_json = PlayerResponseParser::extract_json_object(page.html, kPlayerResponseMarker);
    debug_log("JSON length: " + std::to_string(page.player_json.length()));
    return page;
}

std::vector<YtDl::PlayerSource> YtDl::player_sources(const WatchPage& page, const std::string& video_id) const {
    std::vector<PlayerSource> sources;
    const std::string visitor_data = PlayerJsLocator::extract_visitor_data(page.html);

    // 1. VISIONOS: yt-dlp's JS-less default client. Plain stream URLs, no player
    //    script and no PO token - but the request needs VISITOR_DATA.
    if (visitor_data.empty()) {
        debug_log("InnerTube VISIONOS: pominiety (brak VISITOR_DATA na stronie wideo)");
    } else {
        PlayerSource visionos;
        visionos.label = YoutubeClient::client_label(InnertubeClient::VisionOs);
        visionos.user_agent = YoutubeClient::user_agent_for(InnertubeClient::VisionOs);
        visionos.load_json = [this, video_id, visitor_data] {
            PlayerRequestOptions options;
            options.visitor_data = visitor_data;
            return client_.fetch_player_json(video_id, InnertubeClient::VisionOs, options);
        };
        sources.push_back(std::move(visionos));
    }

    // 2. TV client: needs no PO token, but its URLs carry `n` / signature challenges
    //    that are solved with the player script in embedded QuickJS.
    {
        auto player_js = std::make_shared<std::string>();
        PlayerSource tv;
        tv.label = YoutubeClient::client_label(InnertubeClient::Tv);
        tv.user_agent = YoutubeClient::user_agent_for(InnertubeClient::Tv);
        tv.player_js = player_js;
        tv.load_json = [this, html = page.html, video_id, visitor_data, player_js] {
            const std::string page_path = PlayerJsLocator::find_player_path(html);
            if (page_path.empty()) throw std::runtime_error("Nie znaleziono adresu odtwarzacza (jsUrl) na stronie wideo");
            const std::string tv_path = PlayerJsLocator::tv_player_path(page_path);
            debug_log("odtwarzacz TV: " + tv_path);

            *player_js = client_.download_player_js(tv_path);
            debug_log("pobrano odtwarzacz: " + std::to_string(player_js->size() / 1024) + " KB");

            PlayerRequestOptions options;
            options.signature_timestamp = PlayerJsLocator::extract_signature_timestamp(*player_js);
            options.visitor_data = visitor_data;
            debug_log("signatureTimestamp: " + (options.signature_timestamp.empty() ? std::string("brak") : options.signature_timestamp)
                      + ", visitorData: " + (options.visitor_data.empty() ? "brak" : "jest"));
            return client_.fetch_player_json(video_id, InnertubeClient::Tv, options);
        };
        sources.push_back(std::move(tv));
    }

    // 3. The watch page itself (SABR-only these days, so usually without URLs).
    sources.push_back({"strona wideo", YoutubeClient::browser_user_agent(),
                       [json = page.player_json] { return json; }, nullptr});

    // 4. App clients - handy while they still work for a given video / network.
    for (const InnertubeClient client : {InnertubeClient::Android, InnertubeClient::AndroidVr}) {
        sources.push_back({YoutubeClient::client_label(client), YoutubeClient::user_agent_for(client),
                           [this, video_id, client] { return client_.fetch_player_json(video_id, client); },
                           nullptr});
    }
    return sources;
}

std::string YtDl::finalize_stream_url(const AudioFormat& format, const PlayerSource& source) const {
    const SolverRequest request = StreamUrlResolver::challenges_for(format);
    if (request.empty()) return format.url;

    if (!source.player_js || source.player_js->empty()) {
        if (!format.signature.empty()) {
            throw std::runtime_error("Format wymaga rozwiazania podpisu, a nie ma kodu odtwarzacza");
        }
        return format.url;   // `n` only: try the URL as is
    }
    return StreamUrlResolver::resolve(format, *source.player_js, solver_);
}

VideoInfo YtDl::extract_info(const std::string& url) const {
    return PlayerResponseParser::parse_video_info(load_watch_page(url).player_json);
}

AudioFormat YtDl::get_best_audio_format(const std::string& url) const {
    const WatchPage page = load_watch_page(url);
    const std::string video_id = PlayerResponseParser::parse_video_info(page.player_json).id;

    std::string last_error = "brak zrodel";
    for (const PlayerSource& source : player_sources(page, video_id)) {
        try {
            return AudioFormatSelector::select_best(source.load_json());
        } catch (const std::exception& e) {
            last_error = e.what();
            debug_log(source.label + ": " + last_error);
        }
    }
    throw std::runtime_error("Nie znaleziono formatu audio: " + last_error);
}

std::string YtDl::download_audio(const std::string& url, const std::string& output_dir) const {
    const WatchPage page = load_watch_page(url);
    const VideoInfo info = PlayerResponseParser::parse_video_info(page.player_json);

    // Try each source until one yields a stream that can actually be downloaded.
    http::Response response;
    bool downloaded = false;
    std::string last_error = "brak zrodel";
    for (const PlayerSource& source : player_sources(page, info.id)) {
        try {
            const AudioFormat format = AudioFormatSelector::select_best(source.load_json());
            debug_log(source.label + ": itag " + format.itag + ", " + format.mimeType);

            const std::string stream_url = finalize_stream_url(format, source);
            debug_log("stream URL: " + stream_url);
            debug_log("pobieram audio...");
            response = client_.download_stream(stream_url, source.user_agent);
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

    const std::filesystem::path output_directory = util::path_from_utf8(output_dir);
    std::filesystem::create_directories(output_directory);
    const std::string filename = util::sanitize_filename(info.title);
    const std::filesystem::path input_path = output_directory / util::path_from_utf8(filename + ".webm");
    const std::string output_path = util::path_to_utf8(input_path);

    std::ofstream file(input_path, std::ios::binary);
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
