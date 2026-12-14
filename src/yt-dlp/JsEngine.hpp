#pragma once

#include <string>

struct JSContext;
struct JSRuntime;

namespace ytdl::js {

// Minimal QuickJS wrapper: eval script/source code and call global functions
// that take a single string argument and return a string.
class JsEngine {
public:
    JsEngine();
    ~JsEngine();

    JsEngine(const JsEngine&) = delete;
    JsEngine& operator=(const JsEngine&) = delete;

    // Evaluates code; throws std::runtime_error on a JS exception.
    void eval(const std::string& code);

    // Evaluates code and returns its completion value as a string ("" when
    // the value is undefined or evaluation fails).
    std::string eval_to_string(const std::string& code);

    // Like eval() but swallows JS exceptions (used for the huge player JS).
    void eval_quiet(const std::string& code);

    // Calls global `name` with a single string argument and returns the result.
    // Throws std::runtime_error when the call fails or the result is not a string.
    std::string call_function(const std::string& name, const std::string& argument);

private:
    JSRuntime* runtime_;
    JSContext* context_;
};

} // namespace ytdl::js