#include "Downloader.hpp"

#include "http/HttpClient.hpp"
#include "util/Shell.hpp"
#include "util/Text.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <stdexcept>

using json = nlohmann::json;

namespace ytdl {

namespace {

struct UrlParts {
    std::string host;
    std::string port;
    std::string target;
};

UrlParts parse_url(const std::string& url) {
    const std::string marker = "://";
    const auto scheme_pos = url.find(marker);
    if (scheme_pos == std::string::npos) throw std::runtime_error("Niepoprawny adres URL");

    const std::string scheme = url.substr(0, scheme_pos);
    if (scheme != "https") throw std::runtime_error("Wymagane jest HTTPS");

    const auto authority_start = scheme_pos + marker.size();
    auto slash = url.find('/', authority_start);
    std::string authority = slash == std::string::npos
        ? url.substr(authority_start)
        : url.substr(authority_start, slash - authority_start);

    std::string host = authority;
    std::string port = "443";
    if (auto colon = authority.rfind(':'); colon != std::string::npos) {
        host = authority.substr(0, colon);
        port = authority.substr(colon + 1);
    }

    std::string target = slash == std::string::npos ? "/" : url.substr(slash);
    return {host, port, target};
}

std::string strip_suffix(std::string value) {
    while (!value.empty() && (value.back() == '\r' || value.back() == '\n' || value.back() == ' ')) {
        value.pop_back();
    }
    return value;
}

} // namespace

Downloader::Downloader(std::string instance) : instance_(strip_suffix(std::move(instance))) {
    if (instance_.empty()) instance_ = "https://yewtu.be";
}

std::string Downloader::extract_video_id(const std::string& youtube_url) {
    return util::extract_video_id(youtube_url);
}

std::string Downloader::sanitize_filename(const std::string& name) {
    return util::sanitize_filename(name);
}

std::string Downloader::http_get(const std::string& host,
                                 const std::string& port,
                                 const std::string& target) const {
    http::Request request;
    request.host = host;
    request.port = std::stoi(port);
    request.target = target;
    request.follow_location = true;
    request.connect_timeout_seconds = 15;
    request.read_timeout_seconds = 30;

    try {
        return http::https_request(request).body;
    } catch (const std::exception& ex) {
        throw std::runtime_error("Blad polaczenia z serwerem: " + std::string(ex.what()));
    }
}

Track Downloader::fetch_track(const std::string& youtube_url) const {
    const std::string id = extract_video_id(youtube_url);
    const UrlParts instance = parse_url(instance_);
    const std::string target = "/api/v1/videos/" + id;

    const std::string body = http_get(instance.host, instance.port, target);
    const json data = json::parse(body);

    Track track;
    track.title = data.value("title", id);
    track.author = data.value("author", "Unknown");

    json candidates;
    if (data.contains("adaptiveFormats") && data["adaptiveFormats"].is_array()) {
        candidates = data["adaptiveFormats"];
    } else if (data.contains("formatStreams") && data["formatStreams"].is_array()) {
        candidates = data["formatStreams"];
    }

    long best_bitrate = -1;
    for (const auto& format : candidates) {
        const std::string type = format.value("type", "");
        const std::string url = format.value("url", "");
        if (url.empty()) continue;
        if (!type.empty() && type.find("audio") == std::string::npos) continue;

        const long bitrate = format.value("bitrate", 0);
        if (bitrate > best_bitrate) {
            best_bitrate = bitrate;
            track.audio_url = url;
        }
    }

    if (track.audio_url.empty()) {
        throw std::runtime_error("Serwer nie zwrocil adresu strumienia audio");
    }
    return track;
}

int Downloader::download_local(const std::string& youtube_url,
                               const std::string& output_directory,
                               const std::string& format,
                               const std::string& bitrate,
                               const std::string& yt_dlp_path,
                               const std::string& ffmpeg_path,
                               std::string& final_path) const {
    const std::filesystem::path output_path = util::path_from_utf8(output_directory);
    std::filesystem::create_directories(output_path);
    final_path = util::path_to_utf8(output_path);

    const std::string normalized_bitrate = util::normalize_bitrate(bitrate);

    std::string command = util::shell_quote(yt_dlp_path)
        + " --no-playlist --extract-audio --audio-format " + util::shell_quote(format)
        + " --audio-quality " + util::shell_quote(normalized_bitrate)
        + " --print after_move:filepath";

    if (!ffmpeg_path.empty()) {
        command += " --ffmpeg-location " + util::shell_quote(ffmpeg_path);
    }

    const std::filesystem::path output_template =
        output_path / util::path_from_utf8("%(title)s.%(ext)s");
    command += " --output " + util::shell_quote(util::path_to_utf8(output_template))
        + " " + util::shell_quote(youtube_url);

    return util::run_command(command);
}

int Downloader::convert_audio(const Track& track,
                              const std::string& output_directory,
                              const std::string& format,
                              const std::string& bitrate,
                              std::string& final_path) const {
    const std::filesystem::path output_dir = util::path_from_utf8(output_directory);
    std::filesystem::create_directories(output_dir);

    const std::string base = sanitize_filename(track.title);
    std::filesystem::path out = output_dir / util::path_from_utf8(base + "." + format);
    final_path = util::path_to_utf8(out);

    std::string codec;
    std::string extra_format;
    if (format == "mp3") codec = "libmp3lame";
    else if (format == "m4a") { codec = "aac"; extra_format = "-f adts"; }
    else if (format == "aac") codec = "aac";
    else if (format == "opus") codec = "libopus";
    else if (format == "flac") codec = "flac";
    else if (format == "wav") { codec = "pcm_s16le"; extra_format = "-f wav"; }
    else throw std::runtime_error("Nieobsługiwany format: " + format);

    const std::string normalized_bitrate = util::normalize_bitrate(bitrate);

    std::string command = "ffmpeg -y -hide_banner -loglevel info -stats -stats_period 0.5 "
        "-headers \"Referer: https://www.youtube.com/\r\nUser-Agent: Mozilla/5.0\r\n\" "
        "-i \"" + track.audio_url + "\" -vn -map 0:a:0 "
        "-b:a " + normalized_bitrate + " -c:a " + codec + " " + extra_format + " \"" + final_path + "\"";

    return util::run_command(command);
}

} // namespace ytdl
