#pragma once

#include <map>
#include <string>

namespace ytdl::url {

// Percent-decoding ("%20" -> ' ', '+' -> ' ').
std::string decode(const std::string& input);

// "a=1&b=x%20y" -> {{"a","1"},{"b","x y"}} (keys and values are decoded once).
std::map<std::string, std::string> parse_query(const std::string& query);

// Parts of a `signatureCipher` / `cipher` field.
struct Cipher {
    std::string url;
    std::string signature;        // "s" - encrypted, must be solved with the player script
    std::string signature_param;  // "sp" - name of the query parameter for the solved signature
};

// Throws std::runtime_error when the cipher carries no `url` parameter.
Cipher parse_cipher(const std::string& cipher);

} // namespace ytdl::url
