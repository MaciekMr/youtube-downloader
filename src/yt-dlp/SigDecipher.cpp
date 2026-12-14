#include "SigDecipher.hpp"

#include "JsEngine.hpp"
#include "PlayerResponseParser.hpp"
#include "YoutubeClient.hpp"
#include "util/Log.hpp"

#include <nlohmann/json.hpp>

#include <regex>
#include <stdexcept>
#include <utility>
#include <vector>

namespace ytdl {

namespace {

// yt-dlp's signature-function patterns (extractor/common.py,
// _SIG_NAME_RES), minus the two variants that need regex backreferences.
// Group 1 is the function name in every pattern.
const std::vector<const char*>& sig_name_patterns() {
    static const std::vector<const char*> patterns = {
        R"(\b[cs]\s*&&\s*[adf]\.set\([^,]+\s*,\s*encodeURIComponent\s*\(\s*([a-zA-Z0-9$]+)\()",
        R"(\b[a-zA-Z0-9]+\s*&&\s*[a-zA-Z0-9]+\.set\([^,]+\s*,\s*encodeURIComponent\s*\(\s*([a-zA-Z0-9$]+)\()",
        R"(\bm=([a-zA-Z0-9$]{2,})\(decodeURIComponent\(h\.s\)\))",
        R"(\bc&&\(c=([a-zA-Z0-9$]{2,})\(decodeURIComponent\(c\)\))",
        R"((?:\b|[^a-zA-Z0-9$])([a-zA-Z0-9$]{2,})\s*=\s*function\(\s*a\s*\)\s*{\s*a\s*=\s*a\.split\(\s*""\s*\))",
        R"(([a-zA-Z0-9$]+)\s*=\s*function\(\s*a\s*\)\s*{\s*a\s*=\s*a\.split\(\s*""\s*\))",
    };
    return patterns;
}

// PLAYER_JS_URL out of the ytcfg.set(...) call inside the watch page.
std::string extract_player_js_url(const std::string& html) {
    const std::string cfg = PlayerResponseParser::extract_json_object(html, "ytcfg.set");
    if (!cfg.empty()) {
        try {
            const json parsed = json::parse(cfg);
            const auto it = parsed.find("PLAYER_JS_URL");
            if (it != parsed.end() && it->is_string()) return it->get<std::string>();
        } catch (const json::exception&) {
            // fall through to the regex below
        }
    }
    static const std::regex js_fallback(R"("js"\s*:\s*"(/s/player/[^"]+)")");
    std::smatch match;
    if (std::regex_search(html, match, js_fallback)) return match[1].str();
    return {};
}

} // namespace

SigDecipher::SigDecipher(const YoutubeClient& client, std::string watch_page_html)
    : client_(client)
    , watch_page_html_(std::move(watch_page_html)) {}

bool SigDecipher::ready() const {
    return ready_;
}

bool SigDecipher::ensure_ready() {
    if (ready_) return true;

    const std::string js_path = extract_player_js_url(watch_page_html_);
    if (js_path.empty()) {
        util::debug_log("sig-decipher: nie znaleziono PLAYER_JS_URL");
        return false;
    }
    const std::string js_url = js_path.starts_with("http")
        ? js_path
        : "https://www.youtube.com" + js_path;
    util::debug_log("sig-decipher: pobieram base.js: " + js_url);

    std::string base_js;
    try {
        base_js = client_.download_watch_page(js_url);
    } catch (const std::exception& e) {
        util::debug_log(std::string("sig-decipher: blad pobierania base.js: ") + e.what());
        return false;
    }
    util::debug_log("sig-decipher: base.js ma " + std::to_string(base_js.size()) + " bajtow");

    engine_ = std::make_unique<js::JsEngine>();

    // base.js is large and its top level may throw at the very end; functions
    // defined before the throw survive, so evaluate it without raising.
    engine_->eval_quiet(base_js);

    std::string sig_function;
    for (const char* pattern : sig_name_patterns()) {
        std::regex regex(pattern);
        std::smatch match;
        if (std::regex_search(base_js, match, regex)) {
            sig_function = match[1].str();
            break;
        }
    }
    if (sig_function.empty()) {
        util::debug_log("sig-decipher: nie znaleziono funkcji podpisujacej");
        return false;
    }

    const std::string probe = engine_->eval_to_string("typeof " + sig_function);
    if (probe != "function") {
        util::debug_log("sig-decipher: " + sig_function + " nie jest funkcja (" + probe + ")");
        return false;
    }
    util::debug_log("sig-decipher: funkcja podpisujaca to " + sig_function);

    engine_->eval("function __ytdl_decipher(s) { return " + sig_function + "(s); }");
    ready_ = true;
    return true;
}

std::string SigDecipher::decipher(const std::string& signature) {
    if (!engine_) {
        throw std::runtime_error("SigDecipher nie zainicjalizowany");
    }
    return engine_->call_function("__ytdl_decipher", signature);
}

} // namespace ytdl