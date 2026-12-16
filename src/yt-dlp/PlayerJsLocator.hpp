#pragma once

#include <string>

namespace ytdl {

// Finds the pieces of a watch page / player script that the TV client needs.
// Plain string scanning is used on purpose: std::regex is slow (and can overflow
// the stack on MSVC) for multi-megabyte inputs such as base.js.
class PlayerJsLocator {
public:
    // "/s/player/<id>/player_ias.vflset/en_US/base.js" from the watch page
    // (the "jsUrl" / "PLAYER_JS_URL" config value), or "" when absent.
    static std::string find_player_path(const std::string& watch_page_html);

    // Same player id, but the variant the TV client is served with
    // (8-digit signatureTimestamp, "tcl"). Returns "" for an unrecognised path.
    static std::string tv_player_path(const std::string& player_path);

    // signatureTimestamp ("sts") from a player script, or "" when not found.
    static std::string extract_signature_timestamp(const std::string& player_js);

    // VISITOR_DATA / visitorData from a watch page, or "".
    static std::string extract_visitor_data(const std::string& watch_page_html);
};

} // namespace ytdl
