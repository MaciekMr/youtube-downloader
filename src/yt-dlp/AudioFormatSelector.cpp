#include "AudioFormatSelector.hpp"

#include "JsonUtils.hpp"
#include "UrlUtils.hpp"
#include "util/Log.hpp"

#include <functional>
#include <initializer_list>
#include <optional>
#include <regex>
#include <stdexcept>

namespace ytdl {

using json = nlohmann::json;
using util::debug_log;

namespace {

// Resolves the stream URL of one format entry: plain `url`, a (signature)cipher,
// or the SABR URL. Returns "" when the entry has none of them.
std::string resolve_stream_url(const json& fmt,
                               const std::function<std::string(const std::string&)>& decipher) {
    if (std::string plain = json_util::get_string(fmt, "url"); !plain.empty()) return plain;

    for (const char* key : {"signatureCipher", "cipher"}) {
        const std::string cipher = json_util::get_string(fmt, key);
        if (!cipher.empty()) {
            debug_log(std::string("parsing ") + key);
            return url::stream_url_from_cipher(cipher, decipher);
        }
    }

    if (std::string sabr = json_util::get_string(fmt, "serverAbrStreamingUrl"); !sabr.empty()) {
        debug_log("using serverAbrStreamingUrl (SABR)");
        return sabr;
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

std::optional<AudioFormat> parse_audio_format(const json& fmt, SkipCounts& skipped,
                                              const std::function<std::string(const std::string&)>& decipher) {
    const std::string stream_url = resolve_stream_url(fmt, decipher);
    if (stream_url.empty()) {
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
    candidate.url = stream_url;
    candidate.mimeType = mime;
    candidate.itag = read_itag(fmt);
    candidate.bitrate = *bitrate;
    candidate.ext = mime.find("webm") != std::string::npos ? "webm" : "m4a";
    return candidate;
}

} // namespace

AudioFormat AudioFormatSelector::select_best(
    const std::string& player_json,
    const std::function<std::string(const std::string&)>& decipher) {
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
                const auto candidate = parse_audio_format(fmt, skipped, decipher);
                if (candidate && candidate->bitrate > best.bitrate) best = *candidate;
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

} // namespace ytdl
