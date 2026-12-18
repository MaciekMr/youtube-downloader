#include "YtDl.hpp"

#include "AudioFormatSelector.hpp"
#include "PlayerJsLocator.hpp"
#include "PlayerResponseParser.hpp"
#include "StreamUrlResolver.hpp"
#include "util/Log.hpp"
#include "util/Text.hpp"

#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>

namespace ytdl {

using util::debug_log;

namespace {

constexpr const char* kPlayerResponseMarker = "ytInitialPlayerResponse";

void save_stream(const std::filesystem::path& path, const std::string& body) {
    std::ofstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("Nie mozna utworzyc pliku: " + util::path_to_utf8(path));
    file.write(body.data(), static_cast<std::streamsize>(body.size()));
    if (!file) throw std::runtime_error("Blad zapisu pliku: " + util::path_to_utf8(path));
}

} // namespace

YtDl::YtDl(std::string ffmpeg_path)
    : converter_(ffmpeg_path), video_converter_(std::move(ffmpeg_path)) {}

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

std::string YtDl::finalize_stream_url(const StreamFormat& format, const PlayerSource& source) const {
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
    std::string stream_ext = "webm";
    std::string last_error = "brak zrodel";
    for (const PlayerSource& source : player_sources(page, info.id)) {
        try {
            const AudioFormat format = AudioFormatSelector::select_best(source.load_json());
            stream_ext = format.ext;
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
    const std::filesystem::path input_path =
        output_directory / util::path_from_utf8(filename + "." + stream_ext);
    const std::string output_path = util::path_to_utf8(input_path);

    std::ofstream file(input_path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Nie mozna utworzyc pliku: " + output_path);
    }
    file.write(response.body.data(), static_cast<std::streamsize>(response.body.size()));
    file.close();

    return output_path;
}

DownloadedVideo YtDl::download_video(const std::string& url, const std::string& output_dir,
                                     std::optional<int> max_height) const {
    const WatchPage page = load_watch_page(url);
    const VideoInfo info = PlayerResponseParser::parse_video_info(page.player_json);
    const std::filesystem::path output_directory = util::path_from_utf8(output_dir);
    std::filesystem::create_directories(output_directory);

    std::string last_error = "brak zrodel";
    for (const PlayerSource& source : player_sources(page, info.id)) {
        std::filesystem::path video_path;
        std::filesystem::path audio_path;
        try {
            const std::string player_json = source.load_json();
            const VideoFormat video = AudioFormatSelector::select_best_video(player_json, max_height);
            std::optional<AudioFormat> audio;
            try {
                audio = AudioFormatSelector::select_best(player_json);
            } catch (const std::exception&) {
                if (!video.has_audio) throw;
            }

            video_path = output_directory / util::path_from_utf8(
                util::sanitize_filename(info.title) + ".source-video." + video.ext);
            const std::string video_url = finalize_stream_url(video, source);
            debug_log(source.label + ": video itag " + video.itag + ", " + video.mimeType
                      + ", " + std::to_string(video.height) + "p");
            debug_log("pobieram strumien wideo...");
            const http::Response video_response = client_.download_stream(video_url, source.user_agent);
            save_stream(video_path, video_response.body);

            if (audio) {
                audio_path = output_directory / util::path_from_utf8(
                    util::sanitize_filename(info.title) + ".source-audio." + audio->ext);
                const std::string audio_url = finalize_stream_url(*audio, source);
                debug_log(source.label + ": audio itag " + audio->itag + ", " + audio->mimeType);
                debug_log("pobieram strumien audio...");
                const http::Response audio_response = client_.download_stream(audio_url, source.user_agent);
                save_stream(audio_path, audio_response.body);
            }

            return {info.title, util::path_to_utf8(video_path),
                    audio_path.empty() ? std::string() : util::path_to_utf8(audio_path)};
        } catch (const std::exception& e) {
            last_error = e.what();
            debug_log(source.label + ": " + last_error);
            std::error_code remove_error;
            if (!video_path.empty()) std::filesystem::remove(video_path, remove_error);
            if (!audio_path.empty()) std::filesystem::remove(audio_path, remove_error);
        }
    }
    throw std::runtime_error("Pobieranie wideo nieudane (" + last_error + ")");
}

PlayableStreams YtDl::resolve_playable_streams(const std::string& url) const {
    const WatchPage page = load_watch_page(url);
    const VideoInfo info = PlayerResponseParser::parse_video_info(page.player_json);

    std::string last_error = "brak zrodel";
    for (const PlayerSource& source : player_sources(page, info.id)) {
        try {
            const std::string player_json = source.load_json();
            VideoFormat video = AudioFormatSelector::select_best_video(player_json, std::nullopt);
            // Direct playback (the web player) feeds a single `<video>` element,
            // so prefer a muxed format that already contains audio over a
            // video-only + audio pair that would need client-side muxing.
            if (!video.has_audio) {
                if (const auto muxed = AudioFormatSelector::select_best_muxed(player_json)) {
                    debug_log(source.label + ": preferencja strumienia muxed (itag "
                              + muxed->itag + ")");
                    video = *muxed;
                }
            }
            std::optional<AudioFormat> audio;
            if (!video.has_audio) {
                try {
                    audio = AudioFormatSelector::select_best(player_json);
                } catch (const std::exception&) {
                    if (!video.has_audio) throw;
                }
                // A source without audio would play silent - prefer the next one.
                if (!audio) {
                    last_error = source.label + ": brak strumienia audio";
                    debug_log(last_error);
                    continue;
                }
            }

            const std::string video_url = finalize_stream_url(video, source);
            debug_log(source.label + ": odtwarzalne strumienie - wideo itag " + video.itag
                      + (audio ? (", audio itag " + audio->itag) : std::string(" (muxed)")));

            PlayableStreams streams;
            streams.title = info.title;
            streams.video_url = std::move(video_url);
            streams.video_mime = video.mimeType;
            streams.video_ext = std::move(video.ext);
            streams.audio = std::move(audio);
            streams.audio_url = streams.audio ? finalize_stream_url(*streams.audio, source) : std::string();
            streams.user_agent = source.user_agent;
            streams.source_label = source.label;
            return streams;
        } catch (const std::exception& e) {
            last_error = e.what();
            debug_log(source.label + ": " + last_error);
        }
    }
    throw std::runtime_error("Nie udalo sie wybrac strumieni (" + last_error + ")");
}

std::string YtDl::convert_audio(const std::string& input_path,
                                const std::string& output_path,
                                const std::string& format,
                                const std::string& bitrate) const {
    return converter_.convert(input_path, output_path, format, bitrate);
}

std::string YtDl::convert_video(const std::string& video_path, const std::string& audio_path,
                                const std::string& output_path,
                                const std::string& audio_bitrate) const {
    return video_converter_.convert(video_path, audio_path, output_path, false, audio_bitrate);
}

} // namespace ytdl
