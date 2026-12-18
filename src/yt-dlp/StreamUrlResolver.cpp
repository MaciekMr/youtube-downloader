#include "StreamUrlResolver.hpp"

#include "UrlUtils.hpp"

#include <cctype>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

namespace ytdl {

namespace {

void append_utf8(std::string& out, std::uint32_t cp) {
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

// UTF-8 -> code points (BMP is enough here: the solver output only permutes indexes).
std::vector<std::uint32_t> code_points(const std::string& text) {
    std::vector<std::uint32_t> out;
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        std::uint32_t cp = c;
        size_t extra = 0;
        if (c >= 0xE0) { cp = c & 0x0F; extra = 2; }
        else if (c >= 0xC0) { cp = c & 0x1F; extra = 1; }
        ++i;
        for (size_t k = 0; k < extra && i < text.size(); ++k, ++i) {
            cp = (cp << 6) | (static_cast<unsigned char>(text[i]) & 0x3F);
        }
        out.push_back(cp);
    }
    return out;
}

// "chr(0) chr(1) ... chr(n-1)": feeding this to the signature function reveals
// the permutation it applies (yt-dlp does the same and caches it per length).
std::string signature_probe(size_t length) {
    std::string probe;
    for (size_t i = 0; i < length; ++i) append_utf8(probe, static_cast<std::uint32_t>(i));
    return probe;
}

std::string percent_encode(const std::string& value) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

// Position and length of the value of query parameter `name` in `url`
// (npos when absent). Only the part before '#' is searched.
std::pair<size_t, size_t> find_parameter(const std::string& url, const std::string& name) {
    const size_t query_start = url.find('?');
    if (query_start == std::string::npos) return {std::string::npos, 0};
    const size_t end = url.find('#');
    const size_t limit = end == std::string::npos ? url.size() : end;

    const std::string needle = name + "=";
    size_t pos = query_start;
    while (pos < limit) {
        // pos points at '?' or '&'
        const size_t key_start = pos + 1;
        if (url.compare(key_start, needle.size(), needle) == 0) {
            const size_t value_start = key_start + needle.size();
            size_t value_end = url.find('&', value_start);
            if (value_end == std::string::npos || value_end > limit) value_end = limit;
            return {value_start, value_end - value_start};
        }
        pos = url.find('&', key_start);
        if (pos == std::string::npos) break;
    }
    return {std::string::npos, 0};
}

} // namespace

std::string StreamUrlResolver::n_parameter(const std::string& url) {
    const auto [pos, length] = find_parameter(url, "n");
    if (pos == std::string::npos) return {};
    return url::decode(url.substr(pos, length));
}

SolverRequest StreamUrlResolver::challenges_for(const StreamFormat& format) {
    SolverRequest request;
    if (!format.signature.empty()) request.sig.push_back(signature_probe(format.signature.size()));
    if (const std::string n = n_parameter(format.url); !n.empty()) request.n.push_back(n);
    return request;
}

std::string StreamUrlResolver::apply(const StreamFormat& format, const SolverResult& solved) {
    std::string url = format.url;

    // n: replace the parameter value in place
    if (const std::string n = n_parameter(url); !n.empty()) {
        const auto it = solved.n.find(n);
        if (it == solved.n.end()) throw std::runtime_error("Brak rozwiazania wyzwania n");
        const auto [pos, length] = find_parameter(url, "n");
        url.replace(pos, length, percent_encode(it->second));
    }

    // signature: permute the encrypted signature and append it
    if (!format.signature.empty()) {
        const auto it = solved.sig.find(signature_probe(format.signature.size()));
        if (it == solved.sig.end()) throw std::runtime_error("Brak rozwiazania wyzwania sig");

        // The permutation may skip or drop positions, so its length can differ
        // from the signature's (the reference solver vectors do exactly that).
        const std::vector<std::uint32_t> order = code_points(it->second);
        if (order.empty()) throw std::runtime_error("Puste rozwiazanie sig");
        std::string signature;
        for (const std::uint32_t index : order) {
            if (index >= format.signature.size()) throw std::runtime_error("Rozwiazanie sig wskazuje poza podpis");
            signature.push_back(format.signature[index]);
        }

        url += (url.find('?') == std::string::npos ? '?' : '&');
        url += (format.signatureParam.empty() ? std::string("signature") : format.signatureParam) + "=" + signature;
    }
    return url;
}

std::string StreamUrlResolver::resolve(const StreamFormat& format, const std::string& player_js,
                                       const ChallengeSolver& solver) {
    const SolverRequest request = challenges_for(format);
    if (request.empty()) return format.url;
    return apply(format, solver.solve(player_js, request));
}

} // namespace ytdl
