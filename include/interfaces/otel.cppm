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

} // namespace interfaces
