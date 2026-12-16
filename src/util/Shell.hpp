#pragma once

#include <string>

namespace ytdl::util {

// Wraps a value as one command-line argument.
std::string shell_quote(const std::string& value);

// Runs a command line and returns its exit status.
int run_command(const std::string& command);

} // namespace ytdl::util
