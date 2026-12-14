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

std::string stream_url_from_cipher(
    const std::string& cipher,
    const std::function<std::string(const std::string&)>& decipher) {
    // The cipher is a query string whose values are percent-encoded; decode
    // each value exactly once (decoding the whole string first would split
    // the embedded stream URL at its own '&').
    const auto params = parse_query(cipher);

    const auto url_it = params.find("url");
    if (url_it == params.end()) {
        throw std::runtime_error("Nie znaleziono URL w signatureCipher");
    }

    std::string url = url_it->second;
    const auto sig_it = params.find("s");
    if (sig_it != params.end()) {
        std::string signature = sig_it->second;
        if (decipher) {
            try {
                signature = decipher(signature);
            } catch (const std::exception&) {
                // keep the raw signature when deciphering fails
            }
        }
        const auto sp_it = params.find("sp");
        const std::string param_name = sp_it != params.end() ? sp_it->second : "signature";
        url += (url.find('?') == std::string::npos) ? '?' : '&';
        url += param_name + "=" + signature;
    }
    return url;
}

} // namespace ytdl::url
