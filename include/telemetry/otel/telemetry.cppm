export module telemetry:otel_telemetry;

import std;
import interfaces;
import :otel_registry;

namespace telemetry {

// FIXME(clang-tidy): cppcoreguidelines-avoid-non-const-global-variables — thread_local nesting
// stack for the ambient "current span" concept, mirrors `shared::this_handler::current`/
// `current_id` — mutated by every `start_span()`/`ScopedSpan` pop, can't be const for that
// reason.
thread_local inline std::vector<interfaces::SpanContext> t_span_stack;

// FIXME(clang-tidy): cppcoreguidelines-avoid-non-const-global-variables — per-thread RNG state
// for generating trace/span ids, reseeded once per thread on first use.
thread_local inline std::mt19937_64 t_rng{std::random_device{}()};

class CounterCache
{
public:
    std::mutex mutex;
    std::unordered_map<std::string, std::vector<std::shared_ptr<interfaces::ICounter>>> entries;
};

class HistogramCache
{
public:
    std::mutex mutex;
    std::unordered_map<std::string, std::vector<std::shared_ptr<interfaces::IHistogram>>> entries;
};

class NewSpan
{
public:
    interfaces::SpanContext ctx;
    std::vector<std::shared_ptr<interfaces::ISpan>> spans;
};

} // namespace telemetry

export namespace telemetry {

/**
 * @brief RAII handle for one logical span, holding one `interfaces::ISpan` per currently-
 * registered `ITracerProvider` (the fan-out itself) plus the `SpanContext` shared by all of
 * them. Forwards `set_attribute`/`add_event`/`set_status` to every held span. Ending (via
 * `end()`, or the destructor) ends every held span and pops this span back off the calling
 * thread's ambient stack — degrades to a pure context-tracking no-op (empty span list) when
 * zero providers are registered, matching the logger/serde registries' own graceful
 * pre-registration fallback.
 * @warning Expected to nest LIFO like any RAII scope guard — ending out of order (this isn't
 * the top of the calling thread's span stack when it ends) is tolerated (the stack entry
 * matching this span's id gets popped regardless of position) but is a real misuse smell worth
 * noticing if it ever happens.
 */
class ScopedSpan
{
public:
    /**
     * @brief Move ctor — steals `other`'s state and disarms it so its destructor becomes a
     * no-op.
     * @param other the span to move from.
     */
    ScopedSpan(ScopedSpan&& other) noexcept :
        m_context{other.m_context},
        m_spans{std::move(other.m_spans)},
        m_pushed{other.m_pushed},
        m_ended{other.m_ended}
    {
        other.m_pushed = false;
        other.m_ended = true;
    }

    /**
     * @brief Move assignment — ends this span first (if still live), then steals `other`'s
     * state and disarms it.
     * @param other the span to move from.
     * @return `*this`.
     */
    ScopedSpan& operator=(ScopedSpan&& other) noexcept
    {
        if (this != &other) {
            end();
            m_context = other.m_context;
            m_spans = std::move(other.m_spans);
            m_pushed = other.m_pushed;
            m_ended = other.m_ended;
            other.m_pushed = false;
            other.m_ended = true;
        }
        return *this;
    }

    ScopedSpan(const ScopedSpan&) = delete;
    ScopedSpan& operator=(const ScopedSpan&) = delete;

    /**
     * @brief Ends the span (if not already ended) on destruction — the normal RAII path.
     */
    ~ScopedSpan()
    {
        end();
    }

    /**
     * @brief Attaches or overwrites one attribute on every held per-provider span.
     * @param key the attribute key.
     * @param value the attribute value.
     */
    void set_attribute(std::string_view key, const interfaces::AttributeValue& value) noexcept
    {
        for (const auto& span: m_spans) {
            span->set_attribute(key, value);
        }
    }

    /**
     * @brief Records a timestamped event on every held per-provider span.
     * @param name the event name.
     * @param attrs attributes carried on the event, if any.
     */
    void add_event(
        std::string_view name,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        for (const auto& span: m_spans) {
            span->add_event(name, attrs);
        }
    }

    /**
     * @brief Sets this span's completion status on every held per-provider span.
     * @param status OK/ERROR/UNSET.
     * @param description optional human-readable detail.
     */
    void set_status(interfaces::SpanStatus status, std::string_view description = "") noexcept
    {
        for (const auto& span: m_spans) {
            span->set_status(status, description);
        }
    }

    /**
     * @brief Ends every held per-provider span and pops this span off the calling thread's
     * ambient stack. Safe to call more than once (and safe to let the destructor call it again)
     * — the second call is a no-op.
     */
    void end() noexcept
    {
        if (m_ended) {
            return;
        }
        m_ended = true;
        for (const auto& span: m_spans) {
            span->end();
        }
        if (m_pushed) {
            auto& stack = t_span_stack;
            // Normal case: this span is the top of the stack, pop it. Out-of-order end (this
            // span isn't the top) is tolerated — find and erase it wherever it sits rather than
            // corrupting the stack for spans that outlive this one.
            auto it = std::ranges::find_if(
                stack,
                [this](const auto& ctx)
                {
                    return ctx.span_id == m_context.span_id;
                }
            );
            if (it != stack.end()) {
                stack.erase(it);
            }
            m_pushed = false;
        }
    }

    /**
     * @brief This span's trace/span/parent ids — what a caller injects into an outbound
     * `traceparent` header, or captures across a thread hop for later reattachment.
     * @return the span's context.
     */
    [[nodiscard]] const interfaces::SpanContext& context() const noexcept
    {
        return m_context;
    }

private:
    friend class Telemetry;

    ScopedSpan(
        interfaces::SpanContext context,
        std::vector<std::shared_ptr<interfaces::ISpan>> spans,
        bool pushed
    ) :
        m_context{context},
        m_spans{std::move(spans)},
        m_pushed{pushed}
    {
    }

    interfaces::SpanContext m_context;
    std::vector<std::shared_ptr<interfaces::ISpan>> m_spans;
    bool m_pushed{false};
    bool m_ended{false};
};

/**
 * @brief RAII-ish span handle that, unlike `ScopedSpan`, never touches the ambient thread-local
 * stack — for spans whose lifetime spans a genuine async gap (started on one thread, ended when
 * a callback fires later on a possibly different thread), where "ambient nesting" doesn't make
 * sense in the first place since nothing runs "inside" it on any one thread. Used by
 * `client::Register::send()`/`dispatch()` for the typed-client async round-trip: the span
 * is moved into the pending-callback closure at send time and ended from inside `dispatch()`
 * once the response arrives, on whatever thread that turns out to be.
 */
class DetachedSpan
{
public:
    DetachedSpan(DetachedSpan&&) noexcept = default;
    DetachedSpan& operator=(DetachedSpan&&) noexcept = default;
    DetachedSpan(const DetachedSpan&) = delete;
    DetachedSpan& operator=(const DetachedSpan&) = delete;

    /// @brief Ends the span (if not already ended) on destruction — same RAII contract as
    /// `ScopedSpan`, minus any ambient stack involvement.
    ~DetachedSpan()
    {
        end();
    }

    /// @brief Attaches or overwrites one attribute on every held per-provider span.
    void set_attribute(std::string_view key, const interfaces::AttributeValue& value) noexcept
    {
        for (const auto& span: m_spans) {
            span->set_attribute(key, value);
        }
    }

    /// @brief Records a timestamped event on every held per-provider span.
    void add_event(
        std::string_view name,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        for (const auto& span: m_spans) {
            span->add_event(name, attrs);
        }
    }

    /// @brief Sets this span's completion status on every held per-provider span.
    void set_status(interfaces::SpanStatus status, std::string_view description = "") noexcept
    {
        for (const auto& span: m_spans) {
            span->set_status(status, description);
        }
    }

    /// @brief Ends every held per-provider span. Safe to call more than once.
    void end() noexcept
    {
        if (m_ended) {
            return;
        }
        m_ended = true;
        for (const auto& span: m_spans) {
            span->end();
        }
    }

    /// @brief This span's trace/span/parent ids, e.g. for injecting into an outbound
    /// `traceparent` header before the request that owns this span is actually sent.
    [[nodiscard]] const interfaces::SpanContext& context() const noexcept
    {
        return m_context;
    }

private:
    friend class Telemetry;

    DetachedSpan(
        interfaces::SpanContext context,
        std::vector<std::shared_ptr<interfaces::ISpan>> spans
    ) :
        m_context{context},
        m_spans{std::move(spans)}
    {
    }

    interfaces::SpanContext m_context;
    std::vector<std::shared_ptr<interfaces::ISpan>> m_spans;
    bool m_ended{false};
};

class Telemetry
{
private:
    static std::array<std::byte, 8> to_bytes(std::uint64_t value)
    {
        std::array<std::byte, 8> out{};
        for (int i = 0; i < 8; ++i) {
            out[static_cast<std::size_t>(i)] =
                static_cast<std::byte>((value >> (8 * (7 - i))) & 0xFFU);
        }
        return out;
    }

    static std::array<std::byte, 16> generate_trace_id()
    {
        std::array<std::byte, 16> id{};
        auto hi = to_bytes(t_rng());
        auto lo = to_bytes(t_rng());
        std::ranges::copy(hi, id.begin());
        std::ranges::copy(lo, id.begin() + 8);
        return id;
    }

    static std::array<std::byte, 8> generate_span_id()
    {
        return to_bytes(t_rng());
    }

    static CounterCache& counter_cache()
    {
        static CounterCache cache;
        return cache;
    }

    static HistogramCache& histogram_cache()
    {
        static HistogramCache cache;
        return cache;
    }

    static char to_hex_digit(std::uint8_t nibble) noexcept
    {
        return nibble < 10 ? static_cast<char>('0' + nibble)
                           : static_cast<char>('a' + (nibble - 10));
    }

    template<std::size_t N>
    static std::string to_hex(const std::array<std::byte, N>& bytes)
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

    static std::optional<std::uint8_t> from_hex_digit(char c) noexcept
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
    static std::optional<std::array<std::byte, N>> from_hex(std::string_view hex)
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

    static NewSpan build_new_span(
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
            ctx.trace_id = generate_trace_id();
            ctx.parent_span_id = {};
            ctx.sampled = true;
        }
        ctx.span_id = generate_span_id();

        std::vector<std::shared_ptr<interfaces::ISpan>> spans;
        if (auto* registry = TracerRegistry::get_active(); registry != nullptr) {
            spans.reserve(registry->get_providers().size());
            for (const auto& provider: registry->get_providers()) {
                if (auto span = provider->start_span(name, kind, ctx, attrs)) {
                    spans.push_back(std::move(span));
                }
            }
        }

        return NewSpan{ctx, std::move(spans)};
    }

    static void add_counter(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        try {
            auto* registry = MeterRegistry::get_active();
            if (registry == nullptr || !registry->has_provider()) {
                return;
            }
            auto& cache = counter_cache();
            std::scoped_lock lock(cache.mutex);
            auto& counters = cache.entries[std::string{name}];
            if (counters.empty()) {
                counters.reserve(registry->get_providers().size());
                for (const auto& provider: registry->get_providers()) {
                    counters.push_back(provider->create_counter(name, "", ""));
                }
            }
            for (const auto& counter: counters) {
                if (counter) {
                    counter->add(value, attrs);
                }
            }
        } catch (...) {
            // Telemetry must never take the caller down with it.
        }
    }

    static void record_histogram(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) noexcept
    {
        try {
            auto* registry = MeterRegistry::get_active();
            if (registry == nullptr || !registry->has_provider()) {
                return;
            }
            auto& cache = histogram_cache();
            std::scoped_lock lock(cache.mutex);
            auto& histograms = cache.entries[std::string{name}];
            if (histograms.empty()) {
                histograms.reserve(registry->get_providers().size());
                for (const auto& provider: registry->get_providers()) {
                    histograms.push_back(provider->create_histogram(name, "", ""));
                }
            }
            for (const auto& histogram: histograms) {
                if (histogram) {
                    histogram->record(value, attrs);
                }
            }
        } catch (...) {
            // Telemetry must never take the caller down with it.
        }
    }

    static std::string encode_traceparent(const interfaces::SpanContext& ctx)
    {
        return std::format(
            "00-{}-{}-{:02x}",
            to_hex(ctx.trace_id),
            to_hex(ctx.span_id),
            ctx.sampled ? 1 : 0
        );
    }

    static std::optional<interfaces::SpanContext> decode_traceparent(std::string_view header)
    {
        // version(2) '-' trace-id(32) '-' span-id(16) '-' flags(2) == 55 chars for version "00".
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

    [[nodiscard]] inline std::optional<interfaces::SpanContext> ambient_context() const noexcept
    {
        if (t_span_stack.empty()) {
            return std::nullopt;
        }
        return t_span_stack.back();
    }

public:

public:
    /// @brief Starts a span parented to the calling thread's current ambient span.
    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind = interfaces::SpanKind::INTERNAL,
        std::span<const interfaces::Attribute> attrs = {}
    ) const
    {
        auto built = build_new_span(name, kind, ambient_context(), attrs);
        t_span_stack.push_back(built.ctx);
        return ScopedSpan{built.ctx, std::move(built.spans), true};
    }

    /// @brief Starts a span with an explicit parent context.
    [[nodiscard]] ScopedSpan span(
        std::string_view name,
        interfaces::SpanKind kind,
        const interfaces::SpanContext& parent,
        std::span<const interfaces::Attribute> attrs = {}
    ) const
    {
        auto built = build_new_span(name, kind, parent, attrs);
        t_span_stack.push_back(built.ctx);
        return ScopedSpan{built.ctx, std::move(built.spans), true};
    }

    /// @brief Starts a detached span nested under the current ambient context.
    [[nodiscard]] DetachedSpan detached_span(
        std::string_view name,
        interfaces::SpanKind kind,
        std::span<const interfaces::Attribute> attrs = {}
    ) const
    {
        auto built = build_new_span(name, kind, ambient_context(), attrs);
        return DetachedSpan{built.ctx, std::move(built.spans)};
    }

    /// @brief Starts a detached span with an explicit parent.
    [[nodiscard]] DetachedSpan detached_span(
        std::string_view name,
        interfaces::SpanKind kind,
        const std::optional<interfaces::SpanContext>& parent,
        std::span<const interfaces::Attribute> attrs = {}
    ) const
    {
        auto built = build_new_span(name, kind, parent, attrs);
        return DetachedSpan{built.ctx, std::move(built.spans)};
    }

    /// @brief Returns the top of the calling thread's ambient span stack.
    [[nodiscard]] std::optional<interfaces::SpanContext> current_context() const noexcept
    {
        if (t_span_stack.empty()) {
            return std::nullopt;
        }
        return t_span_stack.back();
    }

    /// @brief Encodes a context as a W3C `traceparent` header value.
    [[nodiscard]] std::string format_traceparent(const interfaces::SpanContext& context) const
    {
        return encode_traceparent(context);
    }

    /// @brief Parses a W3C `traceparent` header value.
    [[nodiscard]] std::optional<interfaces::SpanContext>
    parse_traceparent(std::string_view header) const
    {
        return decode_traceparent(header);
    }

    /// @brief Publishes a named event as an OTel counter increment plus log record.
    void event(
        std::string_view event_name,
        std::unordered_map<std::string, std::string> payload = {}
    ) const noexcept
    {
        try {
            std::vector<interfaces::Attribute> attrs;
            attrs.reserve(payload.size());
            for (const auto& [key, value]: payload) {
                attrs.emplace_back(interfaces::Attribute{key, std::string_view{value}});
            }

            add_counter(event_name, 1.0, attrs);

            auto* registry = LogRecordRegistry::get_active();
            if (registry == nullptr || !registry->has_provider()) {
                return;
            }

            const interfaces::LogRecord record{
                .body = event_name,
                .severity = interfaces::LogSeverity::INFO,
                .attrs = std::span<const interfaces::Attribute>{attrs},
            };
            for (const auto& provider: registry->get_providers()) {
                if (provider) {
                    provider->emit(record);
                }
            }
        } catch (...) {
            // Telemetry must never take the caller down with it.
        }
    }

    /// @brief Adds to a named counter.
    void counter(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) const noexcept
    {
        add_counter(name, value, attrs);
    }

    /// @brief Records one observation in a named histogram.
    void histogram(
        std::string_view name,
        double value,
        std::span<const interfaces::Attribute> attrs = {}
    ) const noexcept
    {
        record_histogram(name, value, attrs);
    }
};

inline Telemetry otel{};

} // namespace telemetry
