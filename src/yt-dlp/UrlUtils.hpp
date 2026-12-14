#pragma once

#include <functional>
#include <map>
#include <string>

namespace ytdl::url {

// Percent-decoding ("%20" -> ' ', '+' -> ' ').
std::string decode(const std::string& input);

// "a=1&b=x%20y" -> {{"a","1"},{"b","x y"}} (keys and values are decoded once).
std::map<std::string, std::string> parse_query(const std::string& query);

// Builds the stream URL from a `signatureCipher` / `cipher` field.
// Throws std::runtime_error when the cipher carries no `url` parameter.
// When `decipher` is set it turns the `s` parameter into a usable signature;
// otherwise the raw value is appended as-is.
std::string stream_url_from_cipher(
    const std::string& cipher,
    const std::function<std::string(const std::string&)>& decipher = {});

} // namespace ytdl::url
