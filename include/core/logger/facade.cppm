module;

#include <cstdio>
#include <cstdlib>

export module core_logger:facade;

import std;
import interfaces;
import :registry;

namespace core::logger {

/**
 * @brief Minimum level the stderr fallback path prints.
 * @note Every plugin .so carries its own copy of this module and its own (empty) logger
 * registry, so plugin log calls always land on the fallback path — unfiltered, at debug, per
 * scheduler pass. That produced multi-megabyte logs in minutes. Filter the fallback by level
 * instead; a host that registered loggers still sees everything. Override with
 * `CONGELADO_LOG_LEVEL=debug|info|warning|error`.
 * @return the process-wide fallback threshold.
 */
inline std::atomic<interfaces::LogLevel>& fallback_level() noexcept
{
    static std::atomic<interfaces::LogLevel> level = []
    {
        const char* configured = std::getenv("CONGELADO_LOG_LEVEL");
        if (configured != nullptr) {
            const std::string_view VALUE{configured};
            if (VALUE == "debug") {
                return interfaces::LogLevel::DEBUG;
            }
            if (VALUE == "info") {
                return interfaces::LogLevel::INFO;
            }
            if (VALUE == "warning" || VALUE == "warn") {
                return interfaces::LogLevel::WARNING;
            }
            if (VALUE == "error") {
                return interfaces::LogLevel::ERROR;
            }
        }
        return interfaces::LogLevel::INFO;
    }();
    return level;
}

/**
 * @brief Overrides the stderr fallback threshold (see fallback_level()).
 * @param level lowest level the fallback still prints.
 */
inline void set_fallback_level(interfaces::LogLevel level) noexcept
{
    fallback_level().store(level, std::memory_order_relaxed);
}

// Never throws. Falls back to stderr before any logger is registered.
// After registration, fans out to all registered loggers.
inline void write_to_plugin(interfaces::LogLevel level, std::string_view message) noexcept
{
    try {
        // No active registry, or nothing registered in it yet — fall back to stderr so
        // the message isn't just lost, then bail early since there's no fan-out target to
        // reach.
        auto* active_registry = LoggerRegistry::get_active();
        static const std::vector<std::shared_ptr<interfaces::ILogger>> EMPTY_LOGGERS;
        const auto& all_loggers =
            active_registry != nullptr ? active_registry->get_loggers() : EMPTY_LOGGERS;
        if (all_loggers.empty()) {
            if (level < fallback_level().load(std::memory_order_relaxed)) {
                return;
            }
            std::println(stderr, "[pre-logger] {}", message);
            if (level == interfaces::LogLevel::FATAL) {
                std::abort();
            }
            return;
        }
        // Fan the message out to every registered logger, lowkey a broadcast — Error
        // and Fatal both route through the error() path, everything else through write().
        for (const auto& logger: all_loggers) {
            if (level == interfaces::LogLevel::ERROR || level == interfaces::LogLevel::FATAL) {
                logger->error(message);
            } else {
                logger->write(level, message);
            }
        }
        // Fatal always aborts the process — but only after every logger got its shot
        // at recording the message first.
        if (level == interfaces::LogLevel::FATAL) {
            std::abort();
        }
    } catch (...) {
        // This function must never let an exception escape — a failure while logging
        // is equivalent to the noexcept violation that would otherwise terminate anyway.
        std::abort();
    }
}

} // namespace core::logger

export namespace core::logger {

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void log(interfaces::LogLevel level, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    try {
        write_to_plugin(level, std::format(fmt, std::forward<Args>(args)...));
    } catch (...) {
        std::abort();
    }
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void info(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    try {
        log(interfaces::LogLevel::INFO,
            "|{}| {}",
            name,
            std::format(fmt, std::forward<Args>(args)...));
    } catch (...) {
        std::abort();
    }
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void debug(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    try {
        log(interfaces::LogLevel::DEBUG,
            "|{}| {}",
            name,
            std::format(fmt, std::forward<Args>(args)...));
    } catch (...) {
        std::abort();
    }
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void important(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    try {
        log(interfaces::LogLevel::IMPORTANT,
            "|{}| {}",
            name,
            std::format(fmt, std::forward<Args>(args)...));
    } catch (...) {
        std::abort();
    }
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void warning(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    try {
        log(interfaces::LogLevel::WARNING,
            "|{}| {}",
            name,
            std::format(fmt, std::forward<Args>(args)...));
    } catch (...) {
        std::abort();
    }
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void error(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    try {
        log(interfaces::LogLevel::ERROR,
            "|{}| {}",
            name,
            std::format(fmt, std::forward<Args>(args)...));
    } catch (...) {
        std::abort();
    }
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void fatal(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    try {
        log(interfaces::LogLevel::FATAL,
            "|{}| {}",
            name,
            std::format(fmt, std::forward<Args>(args)...));
    } catch (...) {
        std::abort();
    }
}

} // namespace core::logger

export namespace core::logger::unnamed {

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void info(std::format_string<Args...> fmt, Args&&... args) noexcept
{
    log(interfaces::LogLevel::INFO, fmt, std::forward<Args>(args)...);
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void debug(std::format_string<Args...> fmt, Args&&... args) noexcept
{
    log(interfaces::LogLevel::DEBUG, fmt, std::forward<Args>(args)...);
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void important(std::format_string<Args...> fmt, Args&&... args) noexcept
{
    log(interfaces::LogLevel::IMPORTANT, fmt, std::forward<Args>(args)...);
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void warning(std::format_string<Args...> fmt, Args&&... args) noexcept
{
    log(interfaces::LogLevel::WARNING, fmt, std::forward<Args>(args)...);
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void error(std::format_string<Args...> fmt, Args&&... args) noexcept
{
    log(interfaces::LogLevel::ERROR, fmt, std::forward<Args>(args)...);
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void fatal(std::format_string<Args...> fmt, Args&&... args) noexcept
{
    log(interfaces::LogLevel::FATAL, fmt, std::forward<Args>(args)...);
}

} // namespace core::logger::unnamed

export namespace core::logger::named {
using namespace core::logger;
} // namespace core::logger::named
