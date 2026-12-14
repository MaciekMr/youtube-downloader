#pragma once

#include <nlohmann/json.hpp>

#include <optional>
#include <string>

namespace ytdl::json_util {

// String value of obj[key], or "" when missing / not a string.
inline std::string get_string(const nlohmann::json& obj, const char* key) {
    const auto it = obj.find(key);
    return (it != obj.end() && it->is_string()) ? it->get<std::string>() : std::string();
}

// Integer value of obj[key]; accepts JSON numbers and numeric strings
// (YouTube sends e.g. lengthSeconds as "212").
inline std::optional<int> get_int(const nlohmann::json& obj, const char* key) {
    const auto it = obj.find(key);
    if (it == obj.end()) return std::nullopt;
    if (it->is_number()) return it->get<int>();
    if (it->is_string()) {
        try {
            return std::stoi(it->get<std::string>());
        } catch (...) {
        }
    }
    return std::nullopt;
}

} // namespace ytdl::json_util
