#pragma once

#include <string>

namespace ytdl::util {

// Wraps a value in double quotes (escaping embedded quotes) for use in a
// command line passed to run_command().
std::string shell_quote(const std::string& value);

// Runs a command line through the platform shell (cmd.exe on Windows,
// /bin/sh elsewhere) and returns its exit status.
int run_command(const std::string& command);

} // namespace ytdl::util
