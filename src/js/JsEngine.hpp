#pragma once

#include <chrono>
#include <memory>
#include <string>

namespace ytdl::js {

// Thin RAII wrapper around a QuickJS (quickjs-ng) runtime + context.
// One engine = one isolated global scope; scripts evaluated through the same
// engine share it.
class JsEngine {
public:
    JsEngine();
    ~JsEngine();

    JsEngine(const JsEngine&) = delete;
    JsEngine& operator=(const JsEngine&) = delete;

    // Evaluates `source` as a global script and returns the completion value
    // converted to a string. Throws std::runtime_error with the JS error message
    // and stack when the script throws or the time limit is exceeded.
    std::string eval(const std::string& source, const std::string& filename = "<eval>");

    // globalThis[name] = value (as a JS string).
    void set_global_string(const std::string& name, const std::string& value);

    // Scripts running longer than this are interrupted (default: 120 s).
    void set_time_limit(std::chrono::milliseconds limit);

    struct Impl;   // implementation detail (public only so the interrupt callback can use it)

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace ytdl::js
