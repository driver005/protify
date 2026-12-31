module;

#include <opentelemetry/common/attribute_value.h>
#include <opentelemetry/common/key_value_iterable_view.h>
#include <opentelemetry/context/runtime_context.h>
#include <opentelemetry/logs/logger.h>
#include <opentelemetry/logs/log_record.h>
#include <opentelemetry/logs/provider.h>
#include <opentelemetry/logs/severity.h>
#include <opentelemetry/metrics/meter.h>
#include <opentelemetry/metrics/provider.h>
#include <opentelemetry/metrics/sync_instruments.h>
#include <opentelemetry/nostd/string_view.h>
#include <opentelemetry/trace/context.h>
#include <opentelemetry/trace/provider.h>
#include <opentelemetry/trace/span.h>
#include <opentelemetry/trace/span_context.h>
#include <opentelemetry/trace/span_metadata.h>
#include <opentelemetry/trace/span_startoptions.h>
#include <opentelemetry/trace/tracer.h>

export module telemetry;

import std;
import interfaces;

export namespace telemetry {

/** @brief Minimal RAII handle for one OpenTelemetry span. */
class ScopedSpan
{
public:
    ScopedSpan() noexcept = default;

    ScopedSpan(interfaces::SpanContext context, std::shared_ptr<void> span) :
        m_context{context},
        m_span{std::move(span)}
    {
        if (!m_span) {
            return;
        }
        auto typed = std::shared_ptr<opentelemetry::trace::Span>(
            m_span,
            static_cast<opentelemetry::trace::Span*>(m_span.get())
        );
        auto active = opentelemetry::context::RuntimeContext::GetCurrent().SetValue(
            opentelemetry::trace::kSpanKey,
            typed
        );
        auto token = opentelemetry::context::RuntimeContext::Attach(active);
        m_scope = std::shared_ptr<void>(
            token.release(),
            [](void* ptr)
            {
                delete static_cast<opentelemetry::context::Token*>(ptr);
            }
        );
    }

    ScopedSpan(ScopedSpan&& other) noexcept :
        m_context{other.m_context},
        m_span{std::move(other.m_span)},
        m_scope{std::move(other.m_scope)},
        m_ended{other.m_ended}
    {
        other.m_ended = true;
    }

    ScopedSpan& operator=(ScopedSpan&& other) noexcept
    {
        if (this != &other) {
            end();
            m_context = other.m_context;
            m_span = std::move(other.m_span);
            m_scope = std::move(other.m_scope);
            m_ended = other.m_ended;
            other.m_ended = true;
        }
        return *this;
    }

    ScopedSpan(const ScopedSpan&) = delete;
    ScopedSpan& operator=(const ScopedSpan&) = delete;

    ~ScopedSpan()
    {
        end();
    }

    void set_attribute(std::string_view key, const interfaces::AttributeValue& value) noexcept
    {
        if (m_ended || !m_span) {
            return;
        }
        static_cast<opentelemetry::trace::Span*>(m_span.get())
            ->SetAttribute(
                opentelemetry::nostd::string_view{key.data(), key.size()},
                to_attribute_value(value)
            );
    }

    void add_event(
        std::string_view name,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        if (m_ended || !m_span) {
            return;
        }
        auto attributes = to_attributes(attrs);
        opentelemetry::common::KeyValueIterableView<std::vector<std::pair<
            opentelemetry::nostd::string_view,
            opentelemetry::common::AttributeValue>>> view{attributes};
        static_cast<opentelemetry::trace::Span*>(m_span.get())
            ->AddEvent(
                opentelemetry::nostd::string_view{name.data(), name.size()},
                static_cast<const opentelemetry::common::KeyValueIterable&>(view)
            );
    }

    void set_status(interfaces::SpanStatus status, std::string_view description = "") noexcept
    {
        if (m_ended || !m_span) {
            return;
        }
        auto code = opentelemetry::trace::StatusCode::kUnset;
        switch (status) {
            case interfaces::SpanStatus::UNSET:
                code = opentelemetry::trace::StatusCode::kUnset;
                break;
            case interfaces::SpanStatus::OK:
                code = opentelemetry::trace::StatusCode::kOk;
                break;
            case interfaces::SpanStatus::ERROR:
                code = opentelemetry::trace::StatusCode::kError;
                break;
        }
        static_cast<opentelemetry::trace::Span*>(m_span.get())
            ->SetStatus(
                code,
                opentelemetry::nostd::string_view{description.data(), description.size()}
            );
    }

    void end() noexcept
    {
        if (m_ended) {
            return;
        }
        m_ended = true;
        m_scope.reset();
        if (m_span) {
            static_cast<opentelemetry::trace::Span*>(m_span.get())->End();
            m_span.reset();
        }
    }

    [[nodiscard]] const interfaces::SpanContext& context() const noexcept
    {
        return m_context;
    }

private:
    [[nodiscard]] static opentelemetry::common::AttributeValue
    to_attribute_value(const interfaces::AttributeValue& value) noexcept
    {
        return std::visit(
            [](const auto& item) -> opentelemetry::common::AttributeValue
            {
                using T = std::decay_t<decltype(item)>;
                if constexpr (std::is_same_v<T, std::string_view>) {
                    return opentelemetry::nostd::string_view{item.data(), item.size()};
                } else {
                    return item;
                }
            },
            value
        );
    }

    [[nodiscard]] static std::vector<std::pair<
        opentelemetry::nostd::string_view,
        opentelemetry::common::AttributeValue>>
    to_attributes(std::span<const interfaces::Attribute> attrs)
    {
        using Pair = std::pair<
            opentelemetry::nostd::string_view,
            opentelemetry::common::AttributeValue>;
        std::vector<Pair> out;
        out.reserve(attrs.size());
        for (const auto& attr: attrs) {
            out.emplace_back(
                opentelemetry::nostd::string_view{attr.key.data(), attr.key.size()},
                to_attribute_value(attr.value)
            );
        }
        return out;
    }

    interfaces::SpanContext m_context;
    std::shared_ptr<void> m_span;
    std::shared_ptr<void> m_scope;
    bool m_ended{false};
};

/** @brief Instance-owned telemetry service backed directly by opentelemetry-cpp. */
class Telemetry
{
public:
    Telemetry() noexcept = default;

    void add_logger(std::shared_ptr<interfaces::ILogger> logger)
    {
        if (logger) {
            m_loggers.push_back(std::move(logger));
        }
    }

    void clear_loggers() noexcept
    {
        m_loggers.clear();
    }

    void write_message(interfaces::LogLevel level, std::string_view message) noexcept
    {
        try {
            if (m_loggers.empty()) {
                if (level == interfaces::LogLevel::FATAL) {
                    std::abort();
                }
                return;
            }
            emit_log(level, message, {});
            for (const auto& logger: m_loggers) {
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

    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind = interfaces::SpanKind::INTERNAL,
        std::span<const interfaces::Attribute> attrs = {}
    )
    {
        return start_span(name, kind, std::nullopt, attrs);
    }

    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind,
        const interfaces::SpanContext& parent,
        std::span<const interfaces::Attribute> attrs = {}
    )
    {
        return start_span(name, kind, parent, attrs);
    }

    [[nodiscard]] std::string format_traceparent(const interfaces::SpanContext& context) const
    {
        return std::format(
            "00-{}-{}-{:02x}",
            to_hex(context.trace_id),
            to_hex(context.span_id),
            context.sampled ? 1 : 0
        );
    }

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
            counter(event_name, 1.0, attrs);
            emit_log(interfaces::LogLevel::INFO, event_name, attrs);
        } catch (...) {
        }
    }

    void counter(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        try {
            auto meter =
                opentelemetry::metrics::Provider::GetMeterProvider()->GetMeter("congelado");
            auto counter = meter->CreateDoubleCounter(
                opentelemetry::nostd::string_view{name.data(), name.size()},
                "",
                ""
            );
            if (!counter) {
                return;
            }
            auto attributes = to_attributes(attrs);
            opentelemetry::common::KeyValueIterableView<std::vector<std::pair<
                opentelemetry::nostd::string_view,
                opentelemetry::common::AttributeValue>>> view{attributes};
            counter->Add(
                value,
                static_cast<const opentelemetry::common::KeyValueIterable&>(view),
                opentelemetry::context::Context{}
            );
        } catch (...) {
        }
    }

    void histogram(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        try {
            auto meter =
                opentelemetry::metrics::Provider::GetMeterProvider()->GetMeter("congelado");
            auto histogram = meter->CreateDoubleHistogram(
                opentelemetry::nostd::string_view{name.data(), name.size()},
                "",
                ""
            );
            if (!histogram) {
                return;
            }
            auto attributes = to_attributes(attrs);
            opentelemetry::common::KeyValueIterableView<std::vector<std::pair<
                opentelemetry::nostd::string_view,
                opentelemetry::common::AttributeValue>>> view{attributes};
            histogram->Record(
                value,
                static_cast<const opentelemetry::common::KeyValueIterable&>(view),
                opentelemetry::context::Context{}
            );
        } catch (...) {
        }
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

    [[nodiscard]] static opentelemetry::common::AttributeValue
    to_attribute_value(const interfaces::AttributeValue& value) noexcept
    {
        return std::visit(
            [](const auto& item) -> opentelemetry::common::AttributeValue
            {
                using T = std::decay_t<decltype(item)>;
                if constexpr (std::is_same_v<T, std::string_view>) {
                    return opentelemetry::nostd::string_view{item.data(), item.size()};
                } else {
                    return item;
                }
            },
            value
        );
    }

    [[nodiscard]] static std::vector<std::pair<
        opentelemetry::nostd::string_view,
        opentelemetry::common::AttributeValue>>
    to_attributes(std::span<const interfaces::Attribute> attrs)
    {
        using Pair = std::pair<
            opentelemetry::nostd::string_view,
            opentelemetry::common::AttributeValue>;
        std::vector<Pair> out;
        out.reserve(attrs.size());
        for (const auto& attr: attrs) {
            out.emplace_back(
                opentelemetry::nostd::string_view{attr.key.data(), attr.key.size()},
                to_attribute_value(attr.value)
            );
        }
        return out;
    }

    [[nodiscard]] static opentelemetry::trace::SpanKind to_span_kind(interfaces::SpanKind kind)
    {
        switch (kind) {
            case interfaces::SpanKind::INTERNAL:
                return opentelemetry::trace::SpanKind::kInternal;
            case interfaces::SpanKind::SERVER:
                return opentelemetry::trace::SpanKind::kServer;
            case interfaces::SpanKind::CLIENT:
                return opentelemetry::trace::SpanKind::kClient;
            case interfaces::SpanKind::PRODUCER:
                return opentelemetry::trace::SpanKind::kProducer;
            case interfaces::SpanKind::CONSUMER:
                return opentelemetry::trace::SpanKind::kConsumer;
        }
        return opentelemetry::trace::SpanKind::kInternal;
    }

    [[nodiscard]] static opentelemetry::trace::SpanContext
    to_otel_context(const interfaces::SpanContext& context)
    {
        std::array<std::uint8_t, 16> trace_bytes{};
        for (std::size_t i = 0; i < trace_bytes.size(); ++i) {
            trace_bytes[i] = std::to_integer<std::uint8_t>(context.trace_id[i]);
        }
        std::array<std::uint8_t, 8> span_bytes{};
        for (std::size_t i = 0; i < span_bytes.size(); ++i) {
            span_bytes[i] = std::to_integer<std::uint8_t>(context.span_id[i]);
        }
        return opentelemetry::trace::SpanContext{
            opentelemetry::trace::TraceId{
                opentelemetry::nostd::span<const std::uint8_t, 16>{trace_bytes}
            },
            opentelemetry::trace::SpanId{
                opentelemetry::nostd::span<const std::uint8_t, 8>{span_bytes}
            },
            opentelemetry::trace::TraceFlags{
                static_cast<std::uint8_t>(context.sampled ? 1U : 0U)
            },
            true,
        };
    }

    [[nodiscard]] static interfaces::SpanContext
    from_otel_context(const opentelemetry::trace::SpanContext& context)
    {
        interfaces::SpanContext out;
        const auto trace_id = context.trace_id().Id();
        for (std::size_t i = 0; i < out.trace_id.size(); ++i) {
            out.trace_id[i] = static_cast<std::byte>(trace_id[i]);
        }
        const auto span_id = context.span_id().Id();
        for (std::size_t i = 0; i < out.span_id.size(); ++i) {
            out.span_id[i] = static_cast<std::byte>(span_id[i]);
        }
        out.sampled = context.IsSampled();
        return out;
    }

    [[nodiscard]] ScopedSpan start_span(
        std::string_view name,
        interfaces::SpanKind kind,
        const std::optional<interfaces::SpanContext>& parent,
        std::span<const interfaces::Attribute> attrs
    )
    {
        auto tracer =
            opentelemetry::trace::Provider::GetTracerProvider()->GetTracer("congelado");
        if (!tracer) {
            return ScopedSpan{};
        }

        opentelemetry::trace::StartSpanOptions options;
        options.kind = to_span_kind(kind);
        interfaces::SpanContext public_context;
        if (parent.has_value()) {
            options.parent = to_otel_context(*parent);
            public_context.parent_span_id = parent->span_id;
        } else {
            const auto ACTIVE = opentelemetry::trace::GetSpanContext(
                opentelemetry::context::RuntimeContext::GetCurrent()
            );
            if (ACTIVE.IsValid()) {
                const auto parent_id = ACTIVE.span_id().Id();
                for (std::size_t i = 0; i < public_context.parent_span_id.size(); ++i) {
                    public_context.parent_span_id[i] = static_cast<std::byte>(parent_id[i]);
                }
            }
        }

        auto attributes = to_attributes(attrs);
        opentelemetry::common::KeyValueIterableView<std::vector<std::pair<
            opentelemetry::nostd::string_view,
            opentelemetry::common::AttributeValue>>> view{attributes};
        auto span = tracer->StartSpan(
            opentelemetry::nostd::string_view{name.data(), name.size()},
            static_cast<const opentelemetry::common::KeyValueIterable&>(view),
            options
        );
        if (!span) {
            return ScopedSpan{};
        }
        auto converted = from_otel_context(span->GetContext());
        converted.parent_span_id = public_context.parent_span_id;
        std::shared_ptr<void> opaque{span};
        return ScopedSpan{converted, std::move(opaque)};
    }

    [[nodiscard]] static opentelemetry::logs::Severity to_severity(interfaces::LogLevel level)
    {
        switch (level) {
            case interfaces::LogLevel::DEBUG:
                return opentelemetry::logs::Severity::kDebug;
            case interfaces::LogLevel::INFO:
                return opentelemetry::logs::Severity::kInfo;
            case interfaces::LogLevel::IMPORTANT:
                return opentelemetry::logs::Severity::kInfo;
            case interfaces::LogLevel::WARNING:
                return opentelemetry::logs::Severity::kWarn;
            case interfaces::LogLevel::ERROR:
                return opentelemetry::logs::Severity::kError;
            case interfaces::LogLevel::FATAL:
                return opentelemetry::logs::Severity::kFatal;
        }
        return opentelemetry::logs::Severity::kInfo;
    }

    void emit_log(
        interfaces::LogLevel level,
        std::string_view message,
        std::span<const interfaces::Attribute> attrs
    ) noexcept
    {
        try {
            auto logger =
                opentelemetry::logs::Provider::GetLoggerProvider()->GetLogger("congelado");
            if (!logger) {
                return;
            }
            auto record = logger->CreateLogRecord();
            if (!record) {
                return;
            }
            record->SetSeverity(to_severity(level));
            record->SetBody(
                opentelemetry::common::AttributeValue{
                    opentelemetry::nostd::string_view{message.data(), message.size()}
                }
            );
            for (const auto& attr: attrs) {
                record->SetAttribute(
                    opentelemetry::nostd::string_view{attr.key.data(), attr.key.size()},
                    to_attribute_value(attr.value)
                );
            }
            const auto ACTIVE = opentelemetry::trace::GetSpanContext(
                opentelemetry::context::RuntimeContext::GetCurrent()
            );
            if (ACTIVE.IsValid()) {
                record->SetTraceId(ACTIVE.trace_id());
                record->SetSpanId(ACTIVE.span_id());
                record->SetTraceFlags(ACTIVE.trace_flags());
            }
            logger->EmitLogRecord(std::move(record));
        } catch (...) {
        }
    }

    [[nodiscard]] static char to_hex_digit(std::uint8_t nibble) noexcept
    {
        return nibble < 10 ? static_cast<char>('0' + nibble)
                           : static_cast<char>('a' + (nibble - 10));
    }

    template<std::size_t N>
    [[nodiscard]] static std::string to_hex(const std::array<std::byte, N>& bytes)
    {
        std::string out;
        out.reserve(N * 2);
        for (auto byte: bytes) {
            auto value = std::to_integer<std::uint8_t>(byte);
            out.push_back(to_hex_digit(static_cast<std::uint8_t>(value >> 4)));
            out.push_back(to_hex_digit(static_cast<std::uint8_t>(value & 0x0FU)));
        }
        return out;
    }

    [[nodiscard]] static std::optional<std::uint8_t> from_hex_digit(char c) noexcept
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

    template<std::size_t N>
    [[nodiscard]] static std::optional<std::array<std::byte, N>> from_hex(std::string_view hex)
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

    std::vector<std::shared_ptr<interfaces::ILogger>> m_loggers;
};

} // namespace telemetry
