export module telemetry:otel_telemetry;

import std;
import interfaces;

export namespace telemetry {

class ScopedSpan;
class DetachedSpan;

/**
 * @brief Single call-site facade over the OTel signals.
 *
 * Use `telemetry::otel()` and call methods on it:
 * - `span` / `detached_span` / `current_context` for tracing
 * - `counter` / `histogram` for metrics
 * - `event` for named events (counter + OTel log record)
 * - `format_traceparent` / `parse_traceparent` for W3C propagation
 */
class Telemetry
{
public:
    /**
     * @brief Starts a span parented to the calling thread's current ambient span.
     * @param name the operation name.
     * @param kind the span role.
     * @param attrs attributes to set at start.
     * @return the scoped span.
     */
    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind = interfaces::SpanKind::INTERNAL,
        std::span<const interfaces::Attribute> attrs = {}
    ) const;

    /**
     * @brief Starts a span with an explicit parent context.
     * @param name the operation name.
     * @param kind the span role.
     * @param parent the parent context.
     * @param attrs attributes to set at start.
     * @return the scoped span.
     */
    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind,
        const interfaces::SpanContext& parent,
        std::span<const interfaces::Attribute> attrs = {}
    ) const;

    /**
     * @brief Starts a detached span, nested under the current ambient context by default.
     * @param name the operation name.
     * @param kind the span role.
     * @param attrs attributes to set at start.
     * @return the detached span.
     */
    [[nodiscard]] DetachedSpan detached_span(
        std::string_view name,
        interfaces::SpanKind kind,
        std::span<const interfaces::Attribute> attrs = {}
    ) const;

    /**
     * @brief Starts a detached span with an explicit parent.
     * @param name the operation name.
     * @param kind the span role.
     * @param parent the parent context, or `std::nullopt` for a root span.
     * @param attrs attributes to set at start.
     * @return the detached span.
     */
    [[nodiscard]] DetachedSpan detached_span(
        std::string_view name,
        interfaces::SpanKind kind,
        const std::optional<interfaces::SpanContext>& parent,
        std::span<const interfaces::Attribute> attrs = {}
    ) const;

    /**
     * @brief Returns the top of the calling thread's ambient span stack.
     * @return the current context, or `std::nullopt` when no span is active.
     */
    [[nodiscard]] std::optional<interfaces::SpanContext> current_context() const noexcept;

    /**
     * @brief Encodes a context as a W3C `traceparent` header value.
     * @param context the context to encode.
     * @return the header value.
     */
    [[nodiscard]] std::string format_traceparent(const interfaces::SpanContext& context) const;

    /**
     * @brief Parses a W3C `traceparent` header value.
     * @param header the header value.
     * @return the parsed context, or `std::nullopt` when invalid.
     */
    [[nodiscard]] std::optional<interfaces::SpanContext>
    parse_traceparent(std::string_view header) const;

    /**
     * @brief Publishes a named event (counter + OTel log record).
     * @param name the event name.
     * @param payload optional attributes.
     */
    void event(
        std::string_view name,
        std::unordered_map<std::string, std::string> payload = {}
    ) const noexcept;

    /**
     * @brief Adds to a named counter.
     * @param name the counter name.
     * @param value the amount to add.
     * @param attrs sampled attributes.
     */
    void counter(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) const noexcept;

    /**
     * @brief Records one observation in a named histogram.
     * @param name the histogram name.
     * @param value the observed value.
     * @param attrs sampled attributes.
     */
    void histogram(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) const noexcept;
};

/**
 * @brief The process-wide OTel facade.
 * @return the telemetry facade.
 */
inline Telemetry& otel() noexcept
{
    static Telemetry instance;
    return instance;
}

} // namespace telemetry
