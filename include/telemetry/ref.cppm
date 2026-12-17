export module telemetry:telemetry_ref;

import std;
import interfaces;
import :otel_telemetry;
import span;

export namespace telemetry {

/** @brief Lightweight optional handle to a Telemetry service. */
class TelemetryRef
{
public:
    TelemetryRef() noexcept = default;

    TelemetryRef(std::nullptr_t) noexcept {}

    TelemetryRef(const Telemetry& telemetry) noexcept :
        m_telemetry(&telemetry)
    {
    }

    [[nodiscard]] explicit operator bool() const noexcept
    {
        return m_telemetry != nullptr;
    }

    [[nodiscard]] const Telemetry* get() const noexcept
    {
        return m_telemetry;
    }

    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind = interfaces::SpanKind::INTERNAL,
        std::span<const interfaces::Attribute> attrs = {}
    ) const
    {
        return m_telemetry != nullptr ? m_telemetry->span(name, kind, attrs) : ScopedSpan{};
    }

    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind,
        const interfaces::SpanContext& parent,
        std::span<const interfaces::Attribute> attrs = {}
    ) const
    {
        return m_telemetry != nullptr ? m_telemetry->span(name, kind, parent, attrs) : ScopedSpan{};
    }

    [[nodiscard]] std::optional<interfaces::SpanContext>
    parse_traceparent(std::string_view header) const
    {
        return m_telemetry != nullptr ? m_telemetry->parse_traceparent(header) : std::nullopt;
    }

    void event(
        std::string_view event_name,
        std::unordered_map<std::string, std::string> payload = {}
    ) const noexcept
    {
        if (m_telemetry != nullptr) {
            m_telemetry->event(event_name, std::move(payload));
        }
    }

    void counter(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) const noexcept
    {
        if (m_telemetry != nullptr) {
            m_telemetry->counter(name, value, attrs);
        }
    }

    void histogram(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) const noexcept
    {
        if (m_telemetry != nullptr) {
            m_telemetry->histogram(name, value, attrs);
        }
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void log(
        interfaces::LogLevel level,
        std::format_string<Args...> fmt,
        Args&&... args
    ) const noexcept
    {
        if (m_telemetry != nullptr) {
            m_telemetry->log(level, fmt, std::forward<Args>(args)...);
        }
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void info(std::string_view name, std::format_string<Args...> fmt, Args&&... args) const noexcept
    {
        if (m_telemetry != nullptr) {
            m_telemetry->info(name, fmt, std::forward<Args>(args)...);
        }
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void debug(
        std::string_view name,
        std::format_string<Args...> fmt,
        Args&&... args
    ) const noexcept
    {
        if (m_telemetry != nullptr) {
            m_telemetry->debug(name, fmt, std::forward<Args>(args)...);
        }
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void important(
        std::string_view name,
        std::format_string<Args...> fmt,
        Args&&... args
    ) const noexcept
    {
        if (m_telemetry != nullptr) {
            m_telemetry->important(name, fmt, std::forward<Args>(args)...);
        }
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void warning(
        std::string_view name,
        std::format_string<Args...> fmt,
        Args&&... args
    ) const noexcept
    {
        if (m_telemetry != nullptr) {
            m_telemetry->warning(name, fmt, std::forward<Args>(args)...);
        }
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void error(
        std::string_view name,
        std::format_string<Args...> fmt,
        Args&&... args
    ) const noexcept
    {
        if (m_telemetry != nullptr) {
            m_telemetry->error(name, fmt, std::forward<Args>(args)...);
        }
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void fatal(
        std::string_view name,
        std::format_string<Args...> fmt,
        Args&&... args
    ) const noexcept
    {
        if (m_telemetry != nullptr) {
            m_telemetry->fatal(name, fmt, std::forward<Args>(args)...);
        } else {
            std::abort();
        }
    }

private:
    const Telemetry* m_telemetry{nullptr};
};

} // namespace telemetry
