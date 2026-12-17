module;

#include <cstdio>

export module error:handle_error;

import std;

export namespace io::error::http {

template<bool UseException = false, bool AbortOnError = false, typename Fn = std::monostate>
    requires(std::is_same_v<Fn, std::monostate> || std::invocable<Fn, std::string_view, void*>)
inline void handle_error(std::string_view message, Fn&& callback = {}, void* ctx = nullptr)
{
    // UseException mode just throws and bails, no cap — nothing below this runs.
    if constexpr (UseException) {
        throw std::runtime_error(std::string(message));
    }

    // Otherwise route the message: a real callback gets it, no callback falls back to stderr.
    if constexpr (!std::is_same_v<std::decay_t<Fn>, std::monostate>) {
        std::forward<Fn>(callback)(message, ctx);
    } else {
        std::println(stderr, "Default Log: {}", message);
    }

    // AbortOnError is the last word — if it's set, this never returns to the caller.
    if constexpr (AbortOnError) {
        std::abort();
    }
}


} // namespace io::error::http
