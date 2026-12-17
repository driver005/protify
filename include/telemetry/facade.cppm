module;

export module telemetry:facade;

import std;
import interfaces;
import :otel_telemetry;
import :scoped_span;

namespace telemetry::compat {

/** @brief Temporary compatibility slot for existing ambient call sites. */
[[nodiscard]] inline Telemetry*& active_slot() noexcept
{
    static Telemetry* active{nullptr};
    return active;
}

/** @brief Returns the bound service, or a process-local fallback service. */
[[nodiscard]] inline Telemetry& current() noexcept
{
    if (Telemetry* active = active_slot(); active != nullptr) {
        return *active;
    }
    static Telemetry* fallback = new Telemetry{};
    return *fallback;
}

} // namespace telemetry::compat

export namespace telemetry {

/** @brief Binds the compatibility facade to the runtime-owned service. */
inline void bind_telemetry(Telemetry* telemetry) noexcept
{
    compat::active_slot() = telemetry;
}

/** @brief Compatibility proxy for `telemetry::otel.*` call sites. */
class OtelProxy
{
public:
    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind = interfaces::SpanKind::INTERNAL,
        std::span<const interfaces::Attribute> attrs = {}
    )
    {
        return compat::current().span(name, kind, attrs);
    }

    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind,
        const interfaces::SpanContext& parent,
        std::span<const interfaces::Attribute> attrs = {}
    )
    {
        return compat::current().span(name, kind, parent, attrs);
    }

    [[nodiscard]] std::optional<interfaces::SpanContext>
    parse_traceparent(std::string_view header) const
    {
        return compat::current().parse_traceparent(header);
    }

    void event(
        std::string_view event_name,
        std::unordered_map<std::string, std::string> payload = {}
    ) noexcept
    {
        compat::current().event(event_name, std::move(payload));
    }

    void counter(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        compat::current().counter(name, value, attrs);
    }

    void histogram(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        compat::current().histogram(name, value, attrs);
    }
};

inline OtelProxy otel{};

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void log(interfaces::LogLevel level, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    compat::current().log(level, fmt, std::forward<Args>(args)...);
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void info(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    compat::current().info(name, fmt, std::forward<Args>(args)...);
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void debug(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    compat::current().debug(name, fmt, std::forward<Args>(args)...);
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void important(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    compat::current().important(name, fmt, std::forward<Args>(args)...);
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void warning(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    compat::current().warning(name, fmt, std::forward<Args>(args)...);
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void error(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    compat::current().error(name, fmt, std::forward<Args>(args)...);
}

template<typename... Args>
    requires(std::formattable<Args, char> && ...)
void fatal(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
{
    compat::current().fatal(name, fmt, std::forward<Args>(args)...);
}

} // namespace telemetry
