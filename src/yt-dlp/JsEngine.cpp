#include "JsEngine.hpp"

#include "quickjs.h"

#include <stdexcept>
#include <vector>

namespace ytdl::js {

namespace {

std::string exception_message(JSContext* context) {
    JSValue* exception = JS_GetException(context);
    const char* text = JS_ToCString(context, exception);
    std::string message = text ? text : "<nieznany blad JS>";
    if (text) {
        JS_FreeCString(context, text);
    }
    JS_FreeValue(context, exception);
    return message;
}

} // namespace

JsEngine::JsEngine()
    : runtime_(JS_NewRuntime())
    , context_(JS_NewContext(runtime_)) {
    if (!runtime_ || !context_) {
        throw std::runtime_error("Nie udalo sie utworzyc kontekstu QuickJS");
    }
    // Minimal browser-ish globals; base.js references them at load time.
    eval(
        "var window = globalThis;"
        "var self = globalThis;"
        "var navigator = { userAgent: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
        "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36' };"
        "var document = {"
        "  getElementById: function () { return null; },"
        "  createElement: function () { return {}; },"
        "  querySelector: function () { return null; },"
        "  cookie: ''"
        "};"
        "function setTimeout() { return 0; }"
        "function addEventListener() {}");
}

JsEngine::~JsEngine() {
    JS_FreeContext(context_);
    JS_FreeRuntime(runtime_);
}

void JsEngine::eval(const std::string& code) {
    // Sloppy mode on purpose: player base.js is not strict.
    JSValue* result = JS_Eval(context_, code.c_str(), code.size(), "<ytdl>");
    if (JS_IsException(result)) {
        throw std::runtime_error("Blad JS: " + exception_message(context_));
    }
    JS_FreeValue(context_, result);
}

void JsEngine::eval_quiet(const std::string& code) {
    JSValue* result = JS_Eval(context_, code.c_str(), code.size(), "<ytdl>");
    if (JS_IsException(result)) {
        exception_message(context_);
    }
    JS_FreeValue(context_, result);
}

std::string JsEngine::eval_to_string(const std::string& code) {
    JSValue* result = JS_Eval(context_, code.c_str(), code.size(), "<ytdl>");
    std::string output;
    if (JS_IsException(result)) {
        exception_message(context_);
    } else if (!JS_IsUndefined(result)) {
        size_t length = 0;
        char* text = JS_ToCStringLen(context_, &length, result);
        output.assign(text ? text : "", text ? length : 0);
        if (text) {
            JS_FreeCString(context_, text);
        }
    }
    JS_FreeValue(context_, result);
    return output;
}

std::string JsEngine::call_function(const std::string& name, const std::string& argument) {
    JSValue* global = JS_GetGlobalObject(context_);
    JSValue* fn = JS_GetPropertyStr(context_, global, name.c_str());
    if (JS_IsUndefined(fn) || JS_IsNull(fn)) {
        JS_FreeValue(context_, fn);
        JS_FreeValue(context_, global);
        throw std::runtime_error("Nie znaleziono funkcji JS: " + name);
    }
    if (!JS_IsFunction(context_, fn)) {
        JS_FreeValue(context_, fn);
        JS_FreeValue(context_, global);
        throw std::runtime_error("Wartosc JS nie jest funkcja: " + name);
    }

    JSValue* argv = JS_NewString(context_, argument.c_str());
    JSValue* result = JS_CallFunctionName(context_, global, name.c_str(), 1, &argv);
    JS_FreeValue(context_, argv);

    std::string output;
    if (JS_IsException(result)) {
        throw std::runtime_error("Blad wywolania " + name + ": " + exception_message(context_));
    }
    size_t length = 0;
    char* text = JS_ToCStringLen(context_, &length, result);
    output.assign(text ? text : "", text ? length : 0);
    if (text) {
        JS_FreeCString(context_, text);
    }
    JS_FreeValue(context_, result);
    JS_FreeValue(context_, fn);
    JS_FreeValue(context_, global);
    return output;
}

} // namespace ytdl::js