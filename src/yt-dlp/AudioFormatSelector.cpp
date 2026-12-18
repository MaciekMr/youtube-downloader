#include "AudioFormatSelector.hpp"

#include "JsonUtils.hpp"
#include "UrlUtils.hpp"
#include "util/Log.hpp"

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <regex>
#include <stdexcept>
#include <vector>

namespace ytdl {

using json = nlohmann::json;
using util::debug_log;

namespace {

struct StreamSource {
    std::string url;
    std::string signature;
    std::string signature_param;
};

// Locates the stream URL of one format entry: plain `url`, a (signature)cipher,
// or the SABR URL. `url` is empty when the entry has none of them.
StreamSource resolve_stream_source(const json& fmt) {
    if (std::string plain = json_util::get_string(fmt, "url"); !plain.empty()) return {plain, "", ""};

    for (const char* key : {"signatureCipher", "cipher"}) {
        const std::string cipher = json_util::get_string(fmt, key);
        if (!cipher.empty()) {
            const url::Cipher parts = url::parse_cipher(cipher);
            return {parts.url, parts.signature, parts.signature_param};
        }
    }

    if (std::string sabr = json_util::get_string(fmt, "serverAbrStreamingUrl"); !sabr.empty()) {
        debug_log("using serverAbrStreamingUrl (SABR)");
        return {sabr, "", ""};
    }
    return {};
}

std::string read_itag(const json& fmt) {
    const auto it = fmt.find("itag");
    if (it != fmt.end() && it->is_number()) return std::to_string(it->get<int>());
    if (it != fmt.end() && it->is_string()) return it->get<std::string>();
    return "0";
}

std::optional<int> read_bitrate(const json& fmt, const std::string& mime) {
    if (const auto bitrate = json_util::get_int(fmt, "bitrate")) return bitrate;

    // Fall back to a `bitrate=NNN` parameter inside the mime type.
    static const std::regex bitrate_regex(R"(bitrate=(\d+))");
    std::smatch match;
    if (std::regex_search(mime, match, bitrate_regex)) return std::stoi(match[1].str());
    return std::nullopt;
}

struct SkipCounts {
    int no_url = 0;
    int not_audio = 0;
};

std::optional<AudioFormat> parse_audio_format(const json& fmt, SkipCounts& skipped) {
    const StreamSource source = resolve_stream_source(fmt);
    if (source.url.empty()) {
        ++skipped.no_url;
        return std::nullopt;
    }

    const std::string mime = json_util::get_string(fmt, "mimeType");
    if (mime.find("audio") == std::string::npos) {
        ++skipped.not_audio;
        return std::nullopt;
    }

    const auto bitrate = read_bitrate(fmt, mime);
    if (!bitrate) return std::nullopt;

    AudioFormat candidate;
    candidate.url = source.url;
    candidate.signature = source.signature;
    candidate.signatureParam = source.signature_param;
    candidate.mimeType = mime;
    candidate.itag = read_itag(fmt);
    candidate.bitrate = *bitrate;
    candidate.ext = mime.find("webm") != std::string::npos ? "webm" : "m4a";
    return candidate;
}

bool is_dolby_mime(const std::string& mime) {
    return mime.find("ac-3") != std::string::npos || mime.find("ec-3") != std::string::npos;
}

// Dolby (ac-3/ec-3) preferowane nad AAC/Opus; przy równym kodeku wygrywa bitrate.
bool audio_is_better(const AudioFormat& candidate, const AudioFormat& current) {
    const bool candidate_dolby = is_dolby_mime(candidate.mimeType);
    const bool current_dolby = is_dolby_mime(current.mimeType);
    if (candidate_dolby != current_dolby) return candidate_dolby;
    return candidate.bitrate > current.bitrate;
}

bool format_has_audio(const std::string& mime) {
    return mime.find("mp4a") != std::string::npos
        || mime.find("opus") != std::string::npos
        || mime.find("vorbis") != std::string::npos
        || mime.find("aac") != std::string::npos
        || is_dolby_mime(mime);
}

std::optional<VideoFormat> parse_video_format(const json& fmt, SkipCounts& skipped) {
    const StreamSource source = resolve_stream_source(fmt);
    if (source.url.empty()) {
        ++skipped.no_url;
        return std::nullopt;
    }

    const std::string mime = json_util::get_string(fmt, "mimeType");
    if (mime.find("video/") == std::string::npos) {
        ++skipped.not_audio;
        return std::nullopt;
    }

    VideoFormat candidate;
    candidate.url = source.url;
    candidate.signature = source.signature;
    candidate.signatureParam = source.signature_param;
    candidate.mimeType = mime;
    candidate.bitrate = read_bitrate(fmt, mime).value_or(0);
    candidate.itag = read_itag(fmt);
    candidate.ext = mime.find("webm") != std::string::npos ? "webm" : "mp4";
    candidate.width = json_util::get_int(fmt, "width").value_or(0);
    candidate.height = json_util::get_int(fmt, "height").value_or(0);
    candidate.has_audio = format_has_audio(mime);
    return candidate;
}

bool better_video(const VideoFormat& candidate, const VideoFormat& current) {
    if (candidate.height != current.height) return candidate.height > current.height;
    if (candidate.width != current.width) return candidate.width > current.width;
    return candidate.bitrate > current.bitrate;
}

} // namespace

AudioFormat AudioFormatSelector::select_best(const std::string& player_json) {
    json player_data;
    try {
        player_data = json::parse(player_json);
    } catch (const json::exception& e) {
        throw std::runtime_error(std::string("Błąd parsowania JSON: ") + e.what());
    }

    const auto streaming_it = player_data.find("streamingData");
    debug_log(std::string("player_data contains streamingData: ")
              + ((streaming_it != player_data.end()) ? "yes" : "no"));
    if (streaming_it == player_data.end() || !streaming_it->is_object()) {
        throw std::runtime_error("Brak streamingData w ytInitialPlayerResponse");
    }

    AudioFormat best;
    best.bitrate = -1;
    SkipCounts skipped;

    // Muxed `formats` first; `adaptiveFormats` only when they yielded nothing.
    for (const char* list_name : {"formats", "adaptiveFormats"}) {
        const auto list_it = streaming_it->find(list_name);
        if (list_it == streaming_it->end() || !list_it->is_array()) continue;

        debug_log(std::string(list_name) + " array size: " + std::to_string(list_it->size()));
        for (const json& fmt : *list_it) {
            try {
                const auto candidate = parse_audio_format(fmt, skipped);
                if (candidate && audio_is_better(*candidate, best)) best = *candidate;
            } catch (const std::exception& e) {
                debug_log(std::string("skipping format: ") + e.what());
            }
        }
        if (best.bitrate >= 0) break;
    }
    debug_log("pominiete formaty: bez URL " + std::to_string(skipped.no_url)
              + ", nie-audio " + std::to_string(skipped.not_audio));

    if (best.bitrate < 0) {
        throw std::runtime_error("Nie znaleziono formatu audio");
    }
    return best;
}

VideoFormat AudioFormatSelector::select_best_video(const std::string& player_json,
                                                    std::optional<int> max_height) {
    json player_data;
    try {
        player_data = json::parse(player_json);
    } catch (const json::exception& e) {
        throw std::runtime_error(std::string("Błąd parsowania JSON: ") + e.what());
    }

    const auto streaming_it = player_data.find("streamingData");
    if (streaming_it == player_data.end() || !streaming_it->is_object()) {
        throw std::runtime_error("Brak streamingData w ytInitialPlayerResponse");
    }

    std::vector<VideoFormat> candidates;
    SkipCounts skipped;
    for (const char* list_name : {"adaptiveFormats", "formats"}) {
        const auto list_it = streaming_it->find(list_name);
        if (list_it == streaming_it->end() || !list_it->is_array()) continue;
        for (const json& fmt : *list_it) {
            try {
                if (auto candidate = parse_video_format(fmt, skipped)) {
                    candidates.push_back(std::move(*candidate));
                }
            } catch (const std::exception& e) {
                debug_log(std::string("skipping video format: ") + e.what());
            }
        }
    }
    if (candidates.empty()) throw std::runtime_error("Nie znaleziono formatu wideo");

    bool has_candidate_under_limit = !max_height.has_value();
    if (max_height) {
        has_candidate_under_limit = std::any_of(candidates.begin(), candidates.end(),
            [max_height](const VideoFormat& format) { return format.height <= *max_height; });
    }

    const VideoFormat* best = nullptr;
    for (const VideoFormat& candidate : candidates) {
        if (max_height && has_candidate_under_limit && candidate.height > *max_height) continue;
        const bool better_fallback = best && max_height && !has_candidate_under_limit
            && (candidate.height < best->height
                || (candidate.height == best->height && better_video(candidate, *best)));
        if (!best || better_fallback
            || ((!max_height || has_candidate_under_limit) && better_video(candidate, *best))) {
            best = &candidate;
        }
    }
    return *best;
}

std::optional<VideoFormat> AudioFormatSelector::select_best_muxed(const std::string& player_json) {
    json player_data;
    try {
            player_data = json::parse(player_json);
    } catch (const json::exception& e) {
            throw std::runtime_error(std::string("Błąd parsowania JSON: ") + e.what());
    }

    const auto streaming_it = player_data.find("streamingData");
    if (streaming_it == player_data.end() || !streaming_it->is_object()) {
            throw std::runtime_error("Brak streamingData w ytInitialPlayerResponse");
    }

    const VideoFormat* best = nullptr;
    for (const char* list_name : {"formats", "adaptiveFormats"}) {
            const auto list_it = streaming_it->find(list_name);
            if (list_it == streaming_it->end() || !list_it->is_array()) continue;
            for (const json& fmt : *list_it) {
                try {
                    SkipCounts skipped;
                    auto candidate = parse_video_format(fmt, skipped);
                    if (!candidate || !candidate->has_audio) continue;
                    if (!best || better_video(*candidate, *best)) best = &*candidate;
                } catch (const std::exception& e) {
                    debug_log(std::string("skipping muxed format: ") + e.what());
                }
            }
    }
    return best ? std::optional<VideoFormat>(*best) : std::nullopt;
}

} // namespace ytdl
