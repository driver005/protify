export module telemetry:scoped_span;

import std;
import interfaces;
import :span_stack;

export namespace telemetry {

class Telemetry;

/** @brief RAII handle for one logical span, holding one span per tracer provider. */
class ScopedSpan
{
public:
    ScopedSpan() noexcept = default;

    ScopedSpan(ScopedSpan&& other) noexcept :
        m_context{other.m_context},
        m_spans{std::move(other.m_spans)},
        m_stack{other.m_stack},
        m_pushed{other.m_pushed},
        m_ended{other.m_ended}
    {
        other.m_pushed = false;
        other.m_ended = true;
    }

    ScopedSpan& operator=(ScopedSpan&& other) noexcept
    {
        if (this != &other) {
            end();
            m_context = other.m_context;
            m_spans = std::move(other.m_spans);
            m_stack = other.m_stack;
            m_pushed = other.m_pushed;
            m_ended = other.m_ended;
            other.m_pushed = false;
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

    /** @brief Attaches or overwrites one attribute on every held span. */
    void set_attribute(std::string_view key, const interfaces::AttributeValue& value) noexcept
    {
        for (const auto& span: m_spans) {
            span->set_attribute(key, value);
        }
    }

    /** @brief Records a timestamped event on every held span. */
    void add_event(
        std::string_view name,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        for (const auto& span: m_spans) {
            span->add_event(name, attrs);
        }
    }

    /** @brief Sets this span's status on every held span. */
    void set_status(interfaces::SpanStatus status, std::string_view description = "") noexcept
    {
        for (const auto& span: m_spans) {
            span->set_status(status, description);
        }
    }

    /** @brief Ends every held span and pops it off the owning service's stack. */
    void end() noexcept
    {
        if (m_ended) {
            return;
        }
        m_ended = true;
        for (const auto& span: m_spans) {
            span->end();
        }
        if (m_pushed && m_stack != nullptr) {
            m_stack->pop(m_context.span_id);
            m_pushed = false;
        }
    }

    /** @brief Gets this span's ids. */
    [[nodiscard]] const interfaces::SpanContext& context() const noexcept
    {
        return m_context;
    }

private:
    friend class Telemetry;

    ScopedSpan(
        interfaces::SpanContext context,
        std::vector<std::shared_ptr<interfaces::ISpan>> spans,
        SpanStack* stack
    ) :
        m_context{context},
        m_spans{std::move(spans)},
        m_stack{stack},
        m_pushed{true}
    {
    }

    interfaces::SpanContext m_context;
    std::vector<std::shared_ptr<interfaces::ISpan>> m_spans;
    SpanStack* m_stack{nullptr};
    bool m_pushed{false};
    bool m_ended{false};
};

} // namespace telemetry
