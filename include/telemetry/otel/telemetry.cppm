export module telemetry:otel_telemetry;

import std;
import interfaces;
import :registry;
import :fallback_logger;
import :span_stack;
import :id_generator;
import :scoped_span;
import :otel_tracer_registry;
import :otel_meter_registry;
import :otel_log_record_registry;

export namespace telemetry {

/** @brief Instance-owned telemetry service for logging, tracing, metrics, and events. */
class Telemetry
{
private:
    struct CounterCache
    {
        std::mutex mutex;
        std::unordered_map<std::string, std::vector<std::shared_ptr<interfaces::ICounter>>> entries;
    };

    struct HistogramCache
    {
        std::mutex mutex;
        std::unordered_map<std::string, std::vector<std::shared_ptr<interfaces::IHistogram>>>
            entries;
    };

    struct NewSpan
    {
        interfaces::SpanContext ctx;
        std::vector<std::shared_ptr<interfaces::ISpan>> spans;
    };

    LoggerRegistry m_loggers;
    TracerRegistry m_tracers;
    MeterRegistry m_meters;
    LogRecordRegistry m_log_records;
    FallbackLogger m_fallback;
    SpanStack m_span_stack;
    IdGenerator m_ids;
    CounterCache m_counters;
    HistogramCache m_histograms;

public:
    Telemetry() noexcept = default;

    /** @brief Builds a service with an explicit stderr fallback threshold. */
    explicit Telemetry(interfaces::LogLevel fallback_level) noexcept :
        m_fallback(fallback_level)
    {
    }

    /** @brief Registered logger fan-out registry. */
    [[nodiscard]] LoggerRegistry& loggers() noexcept
    {
        return m_loggers;
    }

    /** @brief Registered logger fan-out registry. */
    [[nodiscard]] const LoggerRegistry& loggers() const noexcept
    {
        return m_loggers;
    }

    /** @brief Registered tracer provider fan-out registry. */
    [[nodiscard]] TracerRegistry& tracers() noexcept
    {
        return m_tracers;
    }

    /** @brief Registered tracer provider fan-out registry. */
    [[nodiscard]] const TracerRegistry& tracers() const noexcept
    {
        return m_tracers;
    }

    /** @brief Registered meter provider fan-out registry. */
    [[nodiscard]] MeterRegistry& meters() noexcept
    {
        return m_meters;
    }

    /** @brief Registered meter provider fan-out registry. */
    [[nodiscard]] const MeterRegistry& meters() const noexcept
    {
        return m_meters;
    }

    /** @brief Registered log-record provider fan-out registry. */
    [[nodiscard]] LogRecordRegistry& log_records() noexcept
    {
        return m_log_records;
    }

    /** @brief Registered log-record provider fan-out registry. */
    [[nodiscard]] const LogRecordRegistry& log_records() const noexcept
    {
        return m_log_records;
    }

    /** @brief Stderr fallback logger. */
    [[nodiscard]] FallbackLogger& fallback() noexcept
    {
        return m_fallback;
    }

    /** @brief Writes one already-formatted message through the fan-out or fallback path. */
    void write_message(interfaces::LogLevel level, std::string_view message) noexcept
    {
        try {
            const auto& all_loggers = m_loggers.get_loggers();
            if (all_loggers.empty()) {
                m_fallback.write(level, message);
                return;
            }
            for (const auto& logger: all_loggers) {
                if (level == interfaces::LogLevel::ERROR || level == interfaces::LogLevel::FATAL) {
                    logger->error(message);
                } else {
                    logger->write(level, message);
                }
            }
            if (level == interfaces::LogLevel::FATAL) {
                std::abort();
            }
        } catch (...) {
            std::abort();
        }
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void log(interfaces::LogLevel level, std::format_string<Args...> fmt, Args&&... args) noexcept
    {
        try {
            write_message(level, std::format(fmt, std::forward<Args>(args)...));
        } catch (...) {
            std::abort();
        }
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void info(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
    {
        named_log(interfaces::LogLevel::INFO, name, fmt, std::forward<Args>(args)...);
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void debug(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
    {
        named_log(interfaces::LogLevel::DEBUG, name, fmt, std::forward<Args>(args)...);
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void important(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
    {
        named_log(interfaces::LogLevel::IMPORTANT, name, fmt, std::forward<Args>(args)...);
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void warning(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
    {
        named_log(interfaces::LogLevel::WARNING, name, fmt, std::forward<Args>(args)...);
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void error(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
    {
        named_log(interfaces::LogLevel::ERROR, name, fmt, std::forward<Args>(args)...);
    }

    template<typename... Args>
        requires(std::formattable<Args, char> && ...)
    void fatal(std::string_view name, std::format_string<Args...> fmt, Args&&... args) noexcept
    {
        named_log(interfaces::LogLevel::FATAL, name, fmt, std::forward<Args>(args)...);
    }

    /** @brief Starts a span parented to the calling thread's current ambient span. */
    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind = interfaces::SpanKind::INTERNAL,
        std::span<const interfaces::Attribute> attrs = {}
    )
    {
        auto built = build_new_span(name, kind, m_span_stack.current(), attrs);
        m_span_stack.push(built.ctx);
        return ScopedSpan{built.ctx, std::move(built.spans), &m_span_stack};
    }

    /** @brief Starts a span with an explicit parent context. */
    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind,
        const interfaces::SpanContext& parent,
        std::span<const interfaces::Attribute> attrs = {}
    )
    {
        auto built = build_new_span(name, kind, parent, attrs);
        m_span_stack.push(built.ctx);
        return ScopedSpan{built.ctx, std::move(built.spans), &m_span_stack};
    }

    /** @brief Parses a W3C `traceparent` header value. */
    [[nodiscard]] std::optional<interfaces::SpanContext>
    parse_traceparent(std::string_view header) const
    {
        constexpr std::size_t EXPECTED_LEN = 55;
        if (header.size() < EXPECTED_LEN || header.substr(0, 2) != "00" || header[2] != '-' ||
            header[35] != '-' || header[52] != '-') {
            return std::nullopt;
        }
        auto trace_id = from_hex<16>(header.substr(3, 32));
        auto span_id = from_hex<8>(header.substr(36, 16));
        auto flags = from_hex<1>(header.substr(53, 2));
        if (!trace_id.has_value() || !span_id.has_value() || !flags.has_value()) {
            return std::nullopt;
        }
        interfaces::SpanContext ctx;
        ctx.trace_id = *trace_id;
        ctx.span_id = *span_id;
        ctx.sampled = (std::to_integer<std::uint8_t>((*flags)[0]) & 0x1U) != 0;
        return ctx;
    }

    /** @brief Publishes a named event as an OTel counter increment plus log record. */
    void event(
        std::string_view event_name,
        std::unordered_map<std::string, std::string> payload = {}
    ) noexcept
    {
        try {
            std::vector<interfaces::Attribute> attrs;
            attrs.reserve(payload.size());
            for (const auto& [key, value]: payload) {
                attrs.emplace_back(interfaces::Attribute{key, std::string_view{value}});
            }

            add_counter(event_name, 1.0, attrs);

            const auto& providers = m_log_records.get_providers();
            if (providers.empty()) {
                return;
            }

            const interfaces::LogRecord record{
                .body = event_name,
                .severity = interfaces::LogSeverity::INFO,
                .attrs = std::span<const interfaces::Attribute>{attrs},
            };
            for (const auto& provider: providers) {
                if (provider) {
                    provider->emit(record);
                }
            }
        } catch (...) {
        }
    }

    /** @brief Adds to a named counter. */
    void counter(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        add_counter(name, value, attrs);
    }

    /** @brief Records one observation in a named histogram. */
    void histogram(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        record_histogram(name, value, attrs);
    }

private:
    template<typename... Args>
    void named_log(
        interfaces::LogLevel level,
        std::string_view name,
        std::format_string<Args...> fmt,
        Args&&... args
    ) noexcept
    {
        try {
            log(level, "|{}| {}", name, std::format(fmt, std::forward<Args>(args)...));
        } catch (...) {
            std::abort();
        }
    }

    /** @brief Builds a context and one span per registered tracer provider. */
    [[nodiscard]] NewSpan build_new_span(
        std::string_view name,
        interfaces::SpanKind kind,
        const std::optional<interfaces::SpanContext>& parent,
        std::span<const interfaces::Attribute> attrs
    )
    {
        interfaces::SpanContext ctx;
        if (parent.has_value()) {
            ctx.trace_id = parent->trace_id;
            ctx.parent_span_id = parent->span_id;
            ctx.sampled = parent->sampled;
        } else {
            ctx.trace_id = m_ids.trace_id();
            ctx.parent_span_id = {};
            ctx.sampled = true;
        }
        ctx.span_id = m_ids.span_id();

        std::vector<std::shared_ptr<interfaces::ISpan>> spans;
        const auto& providers = m_tracers.get_providers();
        spans.reserve(providers.size());
        for (const auto& provider: providers) {
            if (auto span = provider->start_span(name, kind, ctx, attrs)) {
                spans.push_back(std::move(span));
            }
        }
        return NewSpan{ctx, std::move(spans)};
    }

    /** @brief Adds to cached counters on every registered meter provider. */
    void add_counter(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        try {
            const auto& providers = m_meters.get_providers();
            if (providers.empty()) {
                return;
            }
            std::scoped_lock lock(m_counters.mutex);
            auto& counters = m_counters.entries[std::string{name}];
            if (counters.empty()) {
                counters.reserve(providers.size());
                for (const auto& provider: providers) {
                    counters.push_back(provider->create_counter(name, "", ""));
                }
            }
            for (const auto& counter: counters) {
                if (counter) {
                    counter->add(value, attrs);
                }
            }
        } catch (...) {
        }
    }

    /** @brief Records into cached histograms on every registered meter provider. */
    void record_histogram(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        try {
            const auto& providers = m_meters.get_providers();
            if (providers.empty()) {
                return;
            }
            std::scoped_lock lock(m_histograms.mutex);
            auto& histograms = m_histograms.entries[std::string{name}];
            if (histograms.empty()) {
                histograms.reserve(providers.size());
                for (const auto& provider: providers) {
                    histograms.push_back(provider->create_histogram(name, "", ""));
                }
            }
            for (const auto& histogram: histograms) {
                if (histogram) {
                    histogram->record(value, attrs);
                }
            }
        } catch (...) {
        }
    }

    /** @brief Parses one hex digit, or returns `std::nullopt`. */
    [[nodiscard]] std::optional<std::uint8_t> from_hex_digit(char c) const noexcept
    {
        if (c >= '0' && c <= '9') {
            return static_cast<std::uint8_t>(c - '0');
        }
        if (c >= 'a' && c <= 'f') {
            return static_cast<std::uint8_t>(c - 'a' + 10);
        }
        if (c >= 'A' && c <= 'F') {
            return static_cast<std::uint8_t>(c - 'A' + 10);
        }
        return std::nullopt;
    }

    /** @brief Decodes exactly `2N` hex characters, or returns `std::nullopt`. */
    template<std::size_t N>
    [[nodiscard]] std::optional<std::array<std::byte, N>> from_hex(std::string_view hex) const
    {
        if (hex.size() != N * 2) {
            return std::nullopt;
        }
        std::array<std::byte, N> out{};
        for (std::size_t i = 0; i < N; ++i) {
            auto hi = from_hex_digit(hex[i * 2]);
            auto lo = from_hex_digit(hex[(i * 2) + 1]);
            if (!hi.has_value() || !lo.has_value()) {
                return std::nullopt;
            }
            out[i] = static_cast<std::byte>(static_cast<std::uint8_t>((*hi << 4) | *lo));
        }
        return out;
    }
};

} // namespace telemetry
