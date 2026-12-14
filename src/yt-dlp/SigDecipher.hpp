#pragma once

#include "JsEngine.hpp"

#include <memory>
#include <string>

namespace ytdl {

class YoutubeClient;
namespace js { class JsEngine; }

// Deciphers YouTube `s=` / `n=` signatures by loading the player's base.js
// and calling the signature function inside an embedded QuickJS context.
//
// Initialization is lazy: the base.js URL is taken from the watch page's
// ytcfg (PLAYER_JS_URL), the script is downloaded, evaluated once and the
// signature function is located with yt-dlp's known patterns.
class SigDecipher {
public:
    SigDecipher(const YoutubeClient& client, std::string watch_page_html);

    // Loads and evaluates base.js; returns true when the signature function
    // was found. Safe to call repeatedly.
    bool ensure_ready();

    bool ready() const;

    // Deciphers one signature (or nsig). Throws std::runtime_error when
    // initialization failed or the call throws.
    std::string decipher(const std::string& signature);

private:
    const YoutubeClient& client_;
    std::string watch_page_html_;
    std::unique_ptr<js::JsEngine> engine_;
    bool ready_ = false;
};

} // namespace ytdl