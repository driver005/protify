export module interfaces:otel;

import std;

export namespace interfaces {

enum class SpanKind : std::uint8_t
{
    INTERNAL,
    SERVER,
    CLIENT,
    PRODUCER,
    CONSUMER
};

enum class SpanStatus : std::uint8_t
{
    UNSET,
    OK,
    ERROR
};

enum class LogSeverity : std::uint8_t
{
    DEBUG,
    INFO,
    WARN,
    ERROR,
    FATAL
};

/**
 * @brief One OTel attribute value: the closed set the wire format actually supports.
 * @note A variant, not a template, so it crosses the plugin ABI without instantiating.
 */
using AttributeValue = std::variant<std::string_view, std::int64_t, double, bool>;

/**
 * @brief One key/value attribute attached to a span, event, log record, or metric point.
 */
class Attribute
{
public:
    std::string_view key;
    AttributeValue value;
};

/**
 * @brief W3C trace-context ids for one logical span; plain data, no virtuals.
 * @note The ambient layer generates these once and hands the same context to every provider.
 * @warning All-zero `trace_id`/`span_id` means no context; never pass them off as real ids.
 */
class SpanContext
{
public:
    std::array<std::byte, 16> trace_id{};
    std::array<std::byte, 8> span_id{};
    std::array<std::byte, 8> parent_span_id{};
    bool sampled{true};
};

/**
 * @brief One provider's handle onto one logical span; fan-out lives one level up.
 */
class ISpan
{
public:
    ISpan() = default;
    virtual ~ISpan() = default;
    ISpan(const ISpan&) = delete;
    ISpan& operator=(const ISpan&) = delete;
    ISpan(ISpan&&) = delete;
    ISpan& operator=(ISpan&&) = delete;

    /**
     * @brief Attaches or overwrites one attribute on this span.
     * @param key the attribute key.
     * @param value the attribute value.
     */
    virtual void set_attribute(std::string_view key, const AttributeValue& value) noexcept = 0;

    /**
     * @brief Records a timestamped event on this span.
     * @param name the event name.
     * @param attrs attributes carried on the event, if any.
     */
    virtual void add_event(std::string_view name, std::span<const Attribute> attrs) noexcept = 0;

    /**
     * @brief Sets this span's completion status.
     * @param status OK, ERROR, or UNSET.
     * @param description optional detail, mostly meaningful alongside ERROR.
     */
    virtual void set_status(SpanStatus status, std::string_view description) noexcept = 0;

    /**
     * @brief Marks the span complete, recording the end timestamp.
     * @note Idempotent: `ScopedSpan` may call it explicitly and again from its dtor.
     */
    virtual void end() noexcept = 0;
};

/**
 * @brief Tracing backend as a plugin capability, handed an already-generated `SpanContext`.
 * @note With fan-out, ids must match across providers, so the ambient layer mints them once.
 */
class ITracerProvider
{
public:
    ITracerProvider() = default;
    virtual ~ITracerProvider() = default;
    ITracerProvider(const ITracerProvider&) = delete;
    ITracerProvider& operator=(const ITracerProvider&) = delete;
    ITracerProvider(ITracerProvider&&) = delete;
    ITracerProvider& operator=(ITracerProvider&&) = delete;

    /**
     * @brief Starts a new span under this provider.
     * @param name the operation name, e.g. `"POST /tasks/:id/result"`.
     * @param kind the span's role: server, client, internal, and friends.
     * @param ctx the already-generated trace/span/parent ids to record under.
     * @param attrs attributes to set on the span at start time.
     * @return this provider's handle onto the new span.
     */
    [[nodiscard]] virtual std::shared_ptr<ISpan> start_span(
        std::string_view name,
        SpanKind kind,
        const SpanContext& ctx,
        std::span<const Attribute> attrs
    ) = 0;
};

/**
 * @brief A monotonically increasing counter instrument under one provider.
 */
class ICounter
{
public:
    ICounter() = default;
    virtual ~ICounter() = default;
    ICounter(const ICounter&) = delete;
    ICounter& operator=(const ICounter&) = delete;
    ICounter(ICounter&&) = delete;
    ICounter& operator=(ICounter&&) = delete;

    /**
     * @brief Adds `value` to this counter.
     * @param value the amount to add (non-negative for a true counter).
     * @param attrs attributes (dimensions) this data point carries.
     */
    virtual void add(double value, std::span<const Attribute> attrs) noexcept = 0;
};

/**
 * @brief A distribution instrument under one provider, for durations and latencies.
 */
class IHistogram
{
public:
    IHistogram() = default;
    virtual ~IHistogram() = default;
    IHistogram(const IHistogram&) = delete;
    IHistogram& operator=(const IHistogram&) = delete;
    IHistogram(IHistogram&&) = delete;
    IHistogram& operator=(IHistogram&&) = delete;

    /**
     * @brief Records one observation into this histogram.
     * @param value the observed value.
     * @param attrs attributes (dimensions) this data point carries.
     */
    virtual void record(double value, std::span<const Attribute> attrs) noexcept = 0;
};

/**
 * @brief Metrics backend as a plugin capability, second of `IOtelProvider`'s three.
 * @note `telemetry::MeterRegistry` caches instrument handles, so facade calls stay cheap.
 */
class IMeterProvider
{
public:
    IMeterProvider() = default;
    virtual ~IMeterProvider() = default;
    IMeterProvider(const IMeterProvider&) = delete;
    IMeterProvider& operator=(const IMeterProvider&) = delete;
    IMeterProvider(IMeterProvider&&) = delete;
    IMeterProvider& operator=(IMeterProvider&&) = delete;

    /**
     * @brief Creates or looks up a counter instrument by name.
     * @param name the instrument's name.
     * @param description human-readable description.
     * @param unit the instrument's unit, e.g. `"1"` or `"ms"`.
     * @return a handle to add values through.
     */
    [[nodiscard]] virtual std::shared_ptr<ICounter>
    create_counter(std::string_view name, std::string_view description, std::string_view unit) = 0;

    /**
     * @brief Creates or looks up a histogram instrument by name.
     * @param name the instrument's name.
     * @param description human-readable description.
     * @param unit the instrument's unit, e.g. `"ms"`.
     * @return a handle to record observations through.
     */
    [[nodiscard]] virtual std::shared_ptr<IHistogram> create_histogram(
        std::string_view name,
        std::string_view description,
        std::string_view unit
    ) = 0;
};

/**
 * @brief One OTel log record built by `OtelLogBridge` from a fanned-out log call.
 * @note Carries whatever ambient trace/span context was active on the calling thread.
 */
class LogRecord
{
public:
    std::string_view body;
    LogSeverity severity{LogSeverity::INFO};
    std::span<const Attribute> attrs;
    std::array<std::byte, 16> trace_id{};
    std::array<std::byte, 8> span_id{};
};

/**
 * @brief Log-export backend as a plugin capability, third of `IOtelProvider`'s three.
 * @note Distinct from `ILogger`: that is the fan-out target, this is where logs get exported.
 */
class ILogRecordProvider
{
public:
    ILogRecordProvider() = default;
    virtual ~ILogRecordProvider() = default;
    ILogRecordProvider(const ILogRecordProvider&) = delete;
    ILogRecordProvider& operator=(const ILogRecordProvider&) = delete;
    ILogRecordProvider(ILogRecordProvider&&) = delete;
    ILogRecordProvider& operator=(ILogRecordProvider&&) = delete;

    /**
     * @brief Exports one log record.
     * @param record the record to export.
     */
    virtual void emit(const LogRecord& record) noexcept = 0;
};

/**
 * @brief The aggregate OTel capability a plugin implements, crossing the plugin ABI once.
 * @note Each accessor defaults to `nullptr`, so a plugin may support any subset of signals.
 */
class IOtelProvider
{
public:
    IOtelProvider() = default;
    virtual ~IOtelProvider() = default;
    IOtelProvider(const IOtelProvider&) = delete;
    IOtelProvider& operator=(const IOtelProvider&) = delete;
    IOtelProvider(IOtelProvider&&) = delete;
    IOtelProvider& operator=(IOtelProvider&&) = delete;

    /**
     * @brief This provider's tracer, if it supports the traces signal.
     * @return the tracer provider, or `nullptr` if traces aren't supported.
     */
    [[nodiscard]] virtual ITracerProvider* get_tracer_provider() noexcept
    {
        return nullptr;
    }

    /**
     * @brief This provider's meter, if it supports the metrics signal.
     * @return the meter provider, or `nullptr` if metrics aren't supported.
     */
    [[nodiscard]] virtual IMeterProvider* get_meter_provider() noexcept
    {
        return nullptr;
    }

    /**
     * @brief This provider's log-record exporter, if it supports the logs signal.
     * @return the log-record provider, or `nullptr` if logs aren't supported.
     */
    [[nodiscard]] virtual ILogRecordProvider* get_log_provider() noexcept
    {
        return nullptr;
    }
};

} // namespace interfaces
