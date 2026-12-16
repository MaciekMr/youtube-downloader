#include "UrlUtils.hpp"

#include <stdexcept>

namespace ytdl::url {

namespace {

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

} // namespace

std::string decode(const std::string& input) {
    std::string output;
    output.reserve(input.size());

    for (size_t i = 0; i < input.size(); ++i) {
        const char c = input[i];
        if (c == '%' && i + 2 < input.size() && hex_value(input[i + 1]) >= 0 && hex_value(input[i + 2]) >= 0) {
            output.push_back(static_cast<char>(hex_value(input[i + 1]) * 16 + hex_value(input[i + 2])));
            i += 2;
        } else if (c == '+') {
            output.push_back(' ');
        } else {
            output.push_back(c);
        }
    }
    return output;
}

std::map<std::string, std::string> parse_query(const std::string& query) {
    std::map<std::string, std::string> params;

    size_t pos = 0;
    while (pos < query.size()) {
        size_t amp = query.find('&', pos);
        if (amp == std::string::npos) amp = query.size();

        const std::string pair = query.substr(pos, amp - pos);
        const size_t eq = pair.find('=');
        if (eq != std::string::npos) {
            params[decode(pair.substr(0, eq))] = decode(pair.substr(eq + 1));
        }
        pos = amp + 1;
    }
    return params;
}

Cipher parse_cipher(const std::string& cipher) {
    // The cipher is a query string whose values are percent-encoded; decode
    // each value exactly once (decoding the whole string first would split
    // the embedded stream URL at its own '&').
    const auto params = parse_query(cipher);

    const auto url_it = params.find("url");
    if (url_it == params.end()) {
        throw std::runtime_error("Nie znaleziono URL w signatureCipher");
    }

    Cipher result;
    result.url = url_it->second;
    if (const auto it = params.find("s"); it != params.end()) result.signature = it->second;
    const auto sp_it = params.find("sp");
    result.signature_param = sp_it != params.end() ? sp_it->second : "signature";
    return result;
}

} // namespace ytdl::url
