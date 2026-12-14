#pragma once

#include <iostream>
#include <string>

namespace ytdl::util {

// Single place for the diagnostic output of the "direct" mode.
// Silence it here if the "Debug:" lines are no longer wanted.
inline void debug_log(const std::string& message) {
    std::cout << "Debug: " << message << '\n';
}

} // namespace ytdl::util
