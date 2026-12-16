#include "util/Shell.hpp"

#include <cstdlib>
#include <limits>
#include <stdexcept>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#endif

namespace ytdl::util {

namespace {

#ifdef _WIN32
std::wstring utf8_to_wide(const std::string& value) {
    if (value.empty()) return {};
    if (value.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
        throw std::length_error("Polecenie jest zbyt dlugie");
    }

    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                         static_cast<int>(value.size()), nullptr, 0);
    if (size == 0) {
        throw std::runtime_error("Nie mozna przekonwertowac polecenia z UTF-8");
    }

    std::wstring result(static_cast<std::size_t>(size), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), result.data(), size) != size) {
        throw std::runtime_error("Nie mozna przekonwertowac polecenia z UTF-8");
    }
    return result;
}
#endif

} // namespace

std::string shell_quote(const std::string& value) {
#ifdef _WIN32
    std::string quoted = "\"";
    std::size_t backslashes = 0;
    for (const char ch : value) {
        if (ch == '\\') {
            ++backslashes;
        } else if (ch == '"') {
            quoted.append(backslashes * 2 + 1, '\\');
            quoted.push_back('"');
            backslashes = 0;
        } else {
            quoted.append(backslashes, '\\');
            quoted.push_back(ch);
            backslashes = 0;
        }
    }
    quoted.append(backslashes * 2, '\\');
    quoted.push_back('"');
    return quoted;
#else
    std::string quoted = "\"";
    for (const char ch : value) {
        if (ch == '"') quoted += "\\\"";
        else quoted += ch;
    }
    quoted += "\"";
    return quoted;
#endif
}

int run_command(const std::string& command) {
#ifdef _WIN32
    const std::wstring wide_command = utf8_to_wide(command);
    std::wstring mutable_command = wide_command;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};

    if (!CreateProcessW(nullptr, mutable_command.data(), nullptr, nullptr, TRUE, 0,
                        nullptr, nullptr, &startup, &process)) {
        throw std::runtime_error("Nie mozna uruchomic procesu (kod "
                                 + std::to_string(GetLastError()) + ")");
    }

    CloseHandle(process.hThread);
    const DWORD wait_result = WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exit_code = 0;
    const BOOL got_exit_code = wait_result == WAIT_OBJECT_0
        && GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hProcess);

    if (!got_exit_code) {
        throw std::runtime_error("Nie mozna odczytac kodu zakonczenia procesu");
    }
    return static_cast<int>(exit_code);
#else
    return std::system(command.c_str());
#endif
}

} // namespace ytdl::util
