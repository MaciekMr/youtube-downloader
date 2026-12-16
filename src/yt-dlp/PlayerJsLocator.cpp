#include "PlayerJsLocator.hpp"

#include <cctype>

namespace ytdl {

namespace {

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

void append_utf8(std::string& out, unsigned cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

// Decodes the JS/JSON escape that starts at text[pos] == '\\' into `out` and
// returns how many characters it consumed. ytcfg values are JS-escaped
// ("\x3d", "\u003d", "\/", "\""), not strictly JSON.
size_t unescape_one(const std::string& text, size_t pos, std::string& out) {
    const char kind = text[pos + 1];
    if (kind == 'x' && pos + 3 < text.size()) {
        const int hi = hex_value(text[pos + 2]);
        const int lo = hex_value(text[pos + 3]);
        if (hi >= 0 && lo >= 0) {
            append_utf8(out, static_cast<unsigned>(hi * 16 + lo));
            return 4;
        }
    }
    if (kind == 'u' && pos + 5 < text.size()) {
        unsigned cp = 0;
        bool ok = true;
        for (size_t k = 2; k < 6; ++k) {
            const int digit = hex_value(text[pos + k]);
            if (digit < 0) { ok = false; break; }
            cp = cp * 16 + static_cast<unsigned>(digit);
        }
        if (ok) {
            append_utf8(out, cp);
            return 6;
        }
    }
    out.push_back(kind);   // "\/" -> "/", "\"" -> "\"", "\\\\" -> "\\"
    return 2;
}

// Value of the first `"key": "value"` pair in `text` (JS string escapes such
// as \\x3d, \\u003d, \\/ and \\" are resolved). Returns "" when the key is absent.
std::string json_string_value(const std::string& text, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        size_t i = pos + needle.size();
        pos = i;
        while (i < text.size() && is_space(text[i])) ++i;
        if (i >= text.size() || text[i] != ':') continue;
        ++i;
        while (i < text.size() && is_space(text[i])) ++i;
        if (i >= text.size() || text[i] != '"') continue;
        ++i;

        std::string value;
        while (i < text.size() && text[i] != '"') {
            if (text[i] == '\\' && i + 1 < text.size()) {
                i += unescape_one(text, i, value);
            } else {
                value.push_back(text[i]);
                ++i;
            }
        }
        if (!value.empty()) return value;
    }
    return {};
}

bool is_hex_digit(char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }

// "/s/player/<id>/..." -> id ("" if absent)
std::string player_id(const std::string& path) {
    const std::string marker = "/s/player/";
    const size_t start = path.find(marker);
    if (start == std::string::npos) return {};
    size_t i = start + marker.size();
    const size_t id_start = i;
    while (i < path.size() && is_hex_digit(path[i])) ++i;
    if (i - id_start < 8 || i >= path.size() || path[i] != '/') return {};
    return path.substr(id_start, i - id_start);
}

} // namespace

std::string PlayerJsLocator::find_player_path(const std::string& watch_page_html) {
    for (const char* key : {"jsUrl", "PLAYER_JS_URL"}) {
        const std::string value = json_string_value(watch_page_html, key);
        if (!player_id(value).empty()) return value;
    }
    return {};
}

std::string PlayerJsLocator::tv_player_path(const std::string& player_path) {
    const std::string id = player_id(player_path);
    if (id.empty()) return {};

    // Mirrors yt-dlp: the "tcl" variant is the default for the TV client's
    // 8-digit signatureTimestamp; one known player id needs the TV build.
    if (id == "75013312") {
        return "/s/player/" + id + "/tv-player-ias-tcl.vflset/tv-player-ias-tcl.js";
    }
    return "/s/player/" + id + "/player_ias_tcl.vflset/en_US/base.js";
}

std::string PlayerJsLocator::extract_signature_timestamp(const std::string& player_js) {
    for (const char* key : {"signatureTimestamp", "sts"}) {
        const std::string needle = key;
        size_t pos = 0;
        while ((pos = player_js.find(needle, pos)) != std::string::npos) {
            const size_t before = pos;
            size_t i = pos + needle.size();
            pos = i;

            // `sts` must be a whole identifier, not the tail of another one
            if (before > 0) {
                const char prev = player_js[before - 1];
                if (std::isalnum(static_cast<unsigned char>(prev)) || prev == '_' || prev == '$') continue;
            }

            while (i < player_js.size() && is_space(player_js[i])) ++i;
            if (i >= player_js.size() || player_js[i] != ':') continue;
            ++i;
            while (i < player_js.size() && is_space(player_js[i])) ++i;

            const size_t digits_start = i;
            while (i < player_js.size() && std::isdigit(static_cast<unsigned char>(player_js[i]))) ++i;
            const size_t digits = i - digits_start;
            if (digits >= 5 && digits <= 8) return player_js.substr(digits_start, digits);
        }
    }
    return {};
}

std::string PlayerJsLocator::extract_visitor_data(const std::string& watch_page_html) {
    for (const char* key : {"VISITOR_DATA", "visitorData"}) {
        const std::string value = json_string_value(watch_page_html, key);
        if (!value.empty()) return value;
    }
    return {};
}

} // namespace ytdl
