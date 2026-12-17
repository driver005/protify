module;

#include <cstdio>
#include <cstdlib>

export module telemetry:fallback_logger;

import std;
import interfaces;

export namespace telemetry {

/** @brief Stderr fallback sink used when no logger is registered. */
class FallbackLogger
{
public:
    /** @brief Builds a fallback logger, reading `CONGELADO_LOG_LEVEL` when present. */
    FallbackLogger() noexcept :
        m_level{[]() noexcept
                {
                    const char* configured = std::getenv("CONGELADO_LOG_LEVEL");
                    if (configured == nullptr) {
                        return interfaces::LogLevel::INFO;
                    }
                    const std::string_view value{configured};
                    if (value == "debug") {
                        return interfaces::LogLevel::DEBUG;
                    }
                    if (value == "info") {
                        return interfaces::LogLevel::INFO;
                    }
                    if (value == "warning" || value == "warn") {
                        return interfaces::LogLevel::WARNING;
                    }
                    if (value == "error") {
                        return interfaces::LogLevel::ERROR;
                    }
                    return interfaces::LogLevel::INFO;
                }()}
    {
    }

    /** @brief Explicit fallback threshold. */
    explicit FallbackLogger(interfaces::LogLevel level) noexcept :
        m_level{level}
    {
    }

    /** @brief Overrides the stderr fallback threshold. */
    void set_level(interfaces::LogLevel level) noexcept
    {
        m_level.store(level, std::memory_order_relaxed);
    }

    /** @brief Writes to stderr when `level` passes the threshold; aborts on FATAL. */
    void write(interfaces::LogLevel level, std::string_view message) const noexcept
    {
        if (level < m_level.load(std::memory_order_relaxed)) {
            return;
        }
        std::println(stderr, "[pre-logger] {}", message);
        if (level == interfaces::LogLevel::FATAL) {
            std::abort();
        }
    }

private:
    std::atomic<interfaces::LogLevel> m_level;
};

} // namespace telemetry
