export module interfaces:logger;

import std;

export namespace interfaces {

enum class LogLevel : std::uint8_t
{
    DEBUG,
    INFO,
    IMPORTANT,
    WARNING,
    ERROR,
    FATAL
};

constexpr std::string_view to_string(LogLevel level)
{
    switch (level) {
        case LogLevel::DEBUG:
            return "DEBUG";
        case LogLevel::INFO:
            return "INFO";
        case LogLevel::IMPORTANT:
            return "IMPORTANT";
        case LogLevel::WARNING:
            return "WARNING";
        case LogLevel::ERROR:
            return "ERROR";
        case LogLevel::FATAL:
            return "FATAL";
    }
    // Switch is exhaustive over every LogLevel value, so this only ever fires if something cast
    // in a bogus/out-of-range level from outside the enum — defensive fallback, not dead code.
    return "UNKNOWN";
}

class ILogger
{
public:
    /**
     * @brief Default ctor, kept explicit; the copy/move members below would suppress it.
     */
    ILogger() = default;

    /**
     * @brief Defaulted virtual dtor; loggers clean up fine through the base pointer.
     */
    virtual ~ILogger() = default;

    /**
     * @brief Defaulted copy; no members of its own, so member-wise copy is trivially right.
     */
    ILogger(const ILogger&) = default;
    /**
     * @brief Defaulted copy assignment, same reasoning as the copy ctor.
     */
    ILogger& operator=(const ILogger&) = default;
    /**
     * @brief Defaulted move; nothing owned needs special handling.
     */
    ILogger(ILogger&&) = default;
    /**
     * @brief Defaulted move assignment, completing the set.
     */
    ILogger& operator=(ILogger&&) = default;

    /**
     * @brief Name tag of whichever sink this logger writes to.
     * @return the logger's name.
     */
    [[nodiscard]] virtual std::string_view get_name() const noexcept = 0;

    // The actual logging endpoint. No templates here to keep ABI stable across plugins.
    /**
     * @brief Writes one log line at the given severity.
     * @note Non-templated on purpose: templates would break ABI stability across plugins.
     * @param level the line's severity, debug through fatal.
     * @param message the text to log.
     */
    virtual void write(LogLevel level, std::string_view message) noexcept = 0;

    /**
     * @brief Shorthand for logging at Error severity.
     * @param message the error text.
     */
    virtual void error(std::string_view message) noexcept = 0;
};

} // namespace interfaces
