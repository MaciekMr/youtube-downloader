#include "util/Shell.hpp"

#include <cstdlib>

namespace ytdl::util {

std::string shell_quote(const std::string& value) {
    std::string quoted = "\"";
    for (const char ch : value) {
        if (ch == '"') quoted += "\\\"";
        else quoted += ch;
    }
    quoted += "\"";
    return quoted;
}

int run_command(const std::string& command) {
#ifdef _WIN32
    return std::system(("cmd /d /c \"" + command + "\"").c_str());
#else
    return std::system(command.c_str());
#endif
}

} // namespace ytdl::util
