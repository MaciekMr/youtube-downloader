#include "js/JsEngine.hpp"

#include <quickjs.h>

#include <stdexcept>

namespace ytdl::js {

struct JsEngine::Impl {
    JSRuntime* runtime = nullptr;
    JSContext* context = nullptr;
    std::chrono::steady_clock::time_point deadline{};
    bool timed_out = false;

    std::string to_string(JSValueConst value) const {
        size_t length = 0;
        const char* text = JS_ToCStringLen(context, &length, value);
        if (!text) return "<nie mozna zamienic wartosci JS na tekst>";
        std::string result(text, length);
        JS_FreeCString(context, text);
        return result;
    }

    std::string describe_exception() {
        JSValue exception = JS_GetException(context);
        std::string message = to_string(exception);

        JSValue stack = JS_GetPropertyStr(context, exception, "stack");
        if (!JS_IsUndefined(stack) && !JS_IsException(stack)) {
            const std::string stack_text = to_string(stack);
            if (!stack_text.empty()) message += "\n" + stack_text;
        }
        JS_FreeValue(context, stack);
        JS_FreeValue(context, exception);
        return message;
    }
};

namespace {

int interrupt_handler(JSContext*, void* opaque) {
    auto* impl = static_cast<JsEngine::Impl*>(opaque);
    if (std::chrono::steady_clock::now() > impl->deadline) {
        impl->timed_out = true;
        return 1;
    }
    return 0;
}

} // namespace

JsEngine::JsEngine() : impl_(std::make_unique<Impl>()) {
    impl_->runtime = JS_NewRuntime();
    if (!impl_->runtime) throw std::runtime_error("Nie mozna utworzyc runtime QuickJS");

    JS_SetMemoryLimit(impl_->runtime, static_cast<size_t>(1024) * 1024 * 1024);
    JS_SetInterruptHandler(impl_->runtime, interrupt_handler, impl_.get());

    impl_->context = JS_NewContext(impl_->runtime);
    if (!impl_->context) {
        JS_FreeRuntime(impl_->runtime);
        throw std::runtime_error("Nie mozna utworzyc kontekstu QuickJS");
    }
    set_time_limit(std::chrono::seconds(120));
}

JsEngine::~JsEngine() {
    if (impl_->context) JS_FreeContext(impl_->context);
    if (impl_->runtime) JS_FreeRuntime(impl_->runtime);
}

void JsEngine::set_time_limit(std::chrono::milliseconds limit) {
    impl_->deadline = std::chrono::steady_clock::now() + limit;
    impl_->timed_out = false;
}

std::string JsEngine::eval(const std::string& source, const std::string& filename) {
    JSValue result = JS_Eval(impl_->context, source.c_str(), source.size(), filename.c_str(), JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(result)) {
        const bool timed_out = impl_->timed_out;
        std::string message = impl_->describe_exception();
        if (timed_out) message = "Przekroczono limit czasu skryptu JS (" + filename + ")";
        throw std::runtime_error(message);
    }

    std::string text = impl_->to_string(result);
    JS_FreeValue(impl_->context, result);
    return text;
}

void JsEngine::set_global_string(const std::string& name, const std::string& value) {
    JSValue global = JS_GetGlobalObject(impl_->context);
    JS_SetPropertyStr(impl_->context, global, name.c_str(),
                      JS_NewStringLen(impl_->context, value.data(), value.size()));
    JS_FreeValue(impl_->context, global);
}

} // namespace ytdl::js
