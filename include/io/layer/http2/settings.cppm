module;
// TODO: Remove if std module is fixed i can not switch to libc++ for now so this is really killing
// me
#include <ranges>

export module io_layer_http2:settings;

import std;
import io_types;
import io_extension_ping;
import error;
import io_base_compressions;
import shared;
import telemetry;
import :consts;
import :frame;

export namespace io::layer::http2 {

enum class SettingsState : std::uint8_t
{
    UNACKNOWLEDGED = 0,
    ACKNOWLEDGED = 1,
    IMPLEMENTED = 2
};

} // namespace io::layer::http2

template<>
class std::formatter<io::layer::http2::SettingsState>
{
public:
    /**
     * @brief Accepts any format spec and consumes none of it.
     * @param ctx the parse context.
     * @return an iterator at the start of `ctx`, unmoved — no spec characters consumed.
     */
    static constexpr auto parse(std::format_parse_context& ctx)
    {
        return ctx.begin();
    }

    /**
     * @brief Formats a `SettingsState` as its enumerator name, or `"UNKNOWN"` if it grew legs.
     * @tparam FormatContext the format context type, deduced per `std::format` call site.
     * @param state the state to format.
     * @param ctx the format context to write into.
     * @return an output iterator past the written text.
     */
    template<typename FormatContext>
    auto format(io::layer::http2::SettingsState state, FormatContext& ctx) const
    {
        std::string_view name = "UNKNOWN";
        // Map each known enumerator to its name; anything unrecognized keeps the "UNKNOWN" default.
        switch (state) {
            using enum io::layer::http2::SettingsState;
            case UNACKNOWLEDGED:
                name = "UNACKNOWLEDGED";
                break;
            case ACKNOWLEDGED:
                name = "ACKNOWLEDGED";
                break;
            case IMPLEMENTED:
                name = "IMPLEMENTED";
                break;
        }
        return std::format_to(ctx.out(), "{}", name);
    }
};

export namespace io::layer::http2 {

class Settings
{
public:
    /**
     * @brief Builds a settings set at RFC 9113 defaults: 4096 table, push on, 100 streams.
     * @note Max header list size starts unlimited (`uint32` max), not a spec default.
     */
    explicit Settings(telemetry::Telemetry& telemetry) :
        m_telemetry{&telemetry},
        m_max_header_list_size{std::numeric_limits<std::uint32_t>::max()}
    {
        m_telemetry->debug("http2/settings", "init state={}", m_state);
    }

    /**
     * @brief Applies one decoded id/value pair, validating the three settings that need it.
     * @note Unknown ids are spec-legal and recorded in `m_vendor_settings` for extension hooks.
     * @param setting_id the setting id (0x1 through 0x6 are recognized).
     * @param value the setting value to apply.
     * @throws error::http::ConnectionError for a bad ENABLE_PUSH, window, or frame size.
     */
    void apply(std::uint16_t setting_id, std::uint32_t value)
    {
        // Only ids 0x1-0x6 are recognized; anything else falls through to the default arm
        // per RFC 9113 §6.5.2 — unknown settings get ignored for negotiation, not rejected,
        // but are still recorded for extension hooks to observe.
        switch (setting_id) {
            case 0x1:
                {
                    m_telemetry->debug("http2/settings", "HEADER_TABLE_SIZE={}", value);
                    m_header_table_size = value;
                    return;
                }
            case 0x2:
                {
                    // Spec-mandated: ENABLE_PUSH is strictly boolean on the wire.
                    if (value > 1) {
                        throw error::http::ConnectionError{
                            error::http::Http2ErrorCode::PROTOCOL_ERROR,
                            "SETTINGS_ENABLE_PUSH must be 0 or 1"
                        };
                    }
                    m_telemetry->debug("http2/settings", "ENABLE_PUSH={}", value);
                    m_enable_push = (value == 1);
                    return;
                }
            case 0x3:
                {
                    m_telemetry->debug("http2/settings", "MAX_CONCURRENT_STREAMS={}", value);
                    m_max_concurrent_streams = value;
                    return;
                }
            case 0x4:
                {
                    // Capped at 2^31-1 — anything past that overflows the signed window math
                    // elsewhere.
                    if (value > MAX_INITIAL_WINDOW_SIZE) {
                        throw error::http::ConnectionError{
                            error::http::Http2ErrorCode::FLOW_CONTROL_ERROR,
                            "SETTINGS_INITIAL_WINDOW_SIZE exceeds 2^31-1"
                        };
                    }
                    m_telemetry->debug("http2/settings", "INITIAL_WINDOW_SIZE={}", value);
                    m_initial_window_size = value;
                    return;
                }
            case 0x5:
                {
                    // Must stay inside the spec-defined [16384, 2^24-1] frame-size range.
                    if (value < MIN_FRAME_SIZE || value > MAX_FRAME_SIZE) {
                        throw error::http::ConnectionError{
                            error::http::Http2ErrorCode::PROTOCOL_ERROR,
                            "SETTINGS_MAX_FRAME_SIZE must be in [16384, 2^24-1]"
                        };
                    }
                    m_telemetry->debug("http2/settings", "MAX_FRAME_SIZE={}", value);
                    m_max_frame_size = value;
                    return;
                }
            case 0x6:
                {
                    m_telemetry->debug("http2/settings", "MAX_HEADER_LIST_SIZE={}", value);
                    m_max_header_list_size = value;
                    return;
                }
            default:
                m_telemetry->debug(
                    "http2/settings",
                    "unrecognized setting id={} value={}",
                    setting_id,
                    value
                );
                m_vendor_settings.emplace_back(setting_id, value);
                return;
        }
    }

    /**
     * @brief Copies the six negotiable fields (and vendor ids) from `other`.
     * @note Leaves state, last stream id, ping tracker, and window delta alone on purpose.
     * @param other the decoded settings to copy the negotiated fields from.
     */
    void apply_all(const Settings& other)
    {
        m_telemetry->debug("http2/settings", "apply_all from decoded settings");

        m_header_table_size = other.m_header_table_size;
        m_enable_push = other.m_enable_push;
        m_max_concurrent_streams = other.m_max_concurrent_streams;
        m_initial_window_size = other.m_initial_window_size;
        m_max_frame_size = other.m_max_frame_size;
        m_max_header_list_size = other.m_max_header_list_size;
        // Carry the decoded vendor ids across too, so an `on_remote_settings` observer can read
        // them back off this instance via get_vendor_settings().
        m_vendor_settings = other.m_vendor_settings;
    }

    /**
     * @brief Attaches a vendor setting id/value for `WriteSettingsAdaptor` to emit.
     * @param setting_id the vendor/extension setting id.
     * @param value the value for it.
     */
    void add_local_setting_override(std::uint16_t setting_id, std::uint32_t value)
    {
        m_telemetry->debug("http2/settings", "vendor setting id={} value={}", setting_id, value);

        m_vendor_settings.emplace_back(setting_id, value);
    }

    /**
     * @brief Every vendor id/value pair on this instance: overrides locally, unknown ids remotely.
     * @return the vendor id/value pairs on this instance.
     */
    [[nodiscard]] std::span<const std::pair<std::uint16_t, std::uint32_t>>
    get_vendor_settings() const noexcept
    {
        return m_vendor_settings;
    }

    /**
     * @brief Builds a bare SETTINGS frame with ACK set and an empty payload.
     * @return a ready-to-send SETTINGS ACK frame.
     */
    static FrameBuilder<types::FrameRole::SENDER> generate_ack(
        telemetry::Telemetry& telemetry
    )
    {
        telemetry.debug("http2/settings", "ACK frame");
        return FrameBuilder<types::FrameRole::SENDER>{telemetry}
            .add_type(types::FrameType::SETTINGS)
            .add_flags(types::Flags::ACK)
            .add_stream_id(0)
            .build();
    }

    /**
     * @brief Records the last stream id, e.g. the GOAWAY threshold the peer advertised.
     * @param stream_id the stream id to store.
     */
    void set_last_stream_id(const std::uint32_t& stream_id) noexcept
    {
        m_telemetry->debug("http2/settings", "last_stream_id={}", stream_id);

        m_last_stream_id = stream_id;
    }

    /**
     * @brief Stores the pending send-window delta from an INITIAL_WINDOW_SIZE change.
     * @note Applied to every open stream once the carrying SETTINGS frame is ACKed.
     * @param delta the signed window delta to store — negative if the window shrank.
     */
    void set_delta_window_on_settings(const std::int32_t& delta) noexcept
    {
        m_telemetry->debug("http2/settings", "delta_window={}", delta);

        m_delta_window_on_settings = delta;
    }

    /**
     * @brief Sets the settings-exchange state.
     * @param state the state to store.
     */
    void set_state(const SettingsState& state) noexcept
    {
        m_telemetry->debug("http2/settings", "state={}", state);

        m_state = state;
    }

    /**
     * @brief Bumps and returns the next stream id, stepping by 2 to keep parity.
     * @note Not `Session::next_client_stream()`; this is the low-level id bumper only.
     * @return the newly bumped stream id.
     */
    std::uint32_t next_stream_id() noexcept
    {
        m_telemetry->debug("http2/settings", "next stream id={}", m_last_stream_id + 2);

        return m_last_stream_id += 2;
    }

    /**
     * @brief Whether the settings exchange is fully done.
     * @return true if state is IMPLEMENTED.
     */
    [[nodiscard]] bool is_finished() const noexcept
    {
        return m_state == SettingsState::IMPLEMENTED;
    }

    /**
     * @brief Whether the peer's SETTINGS is ACKed but window deltas are still pending.
     * @return true if state is ACKNOWLEDGED.
     */
    [[nodiscard]] bool is_acknowledged() const noexcept
    {
        return m_state == SettingsState::ACKNOWLEDGED;
    }

    /**
     * @brief Returns SETTINGS_HEADER_TABLE_SIZE.
     * @return the HPACK dynamic table size this side is willing to use.
     */
    [[nodiscard]] const std::uint32_t& get_header_table_size() const noexcept
    {
        return m_header_table_size;
    }

    /**
     * @brief Returns SETTINGS_ENABLE_PUSH.
     * @return true if server push is enabled.
     */
    [[nodiscard]] const bool& get_enable_push() const noexcept
    {
        return m_enable_push;
    }

    /**
     * @brief Returns SETTINGS_MAX_CONCURRENT_STREAMS.
     * @return the max number of streams the remote may open simultaneously.
     */
    [[nodiscard]] const std::uint32_t& get_max_concurrent_streams() const noexcept
    {
        return m_max_concurrent_streams;
    }

    /**
     * @brief Returns SETTINGS_INITIAL_WINDOW_SIZE.
     * @return the initial flow-control window for new streams.
     */
    [[nodiscard]] const std::uint32_t& get_initial_window_size() const noexcept
    {
        return m_initial_window_size;
    }

    /**
     * @brief Returns SETTINGS_MAX_FRAME_SIZE.
     * @return the max frame payload size this side accepts.
     */
    [[nodiscard]] const std::uint32_t& get_max_frame_size() const noexcept
    {
        return m_max_frame_size;
    }

    /**
     * @brief Returns SETTINGS_MAX_HEADER_LIST_SIZE.
     * @return the advisory max total header field size this side accepts.
     */
    [[nodiscard]] const std::uint32_t& get_max_header_list_size() const noexcept
    {
        return m_max_header_list_size;
    }

    /**
     * @brief Returns the recorded last stream id (GOAWAY threshold).
     * @return the last stream id.
     */
    [[nodiscard]] const std::uint32_t& get_last_stream_id() const noexcept
    {
        return m_last_stream_id;
    }

    /**
     * @brief Mutable access to the PING round-trip tracker.
     * @return the ping tracker.
     */
    io::extension::ping::PingTracker& get_ping_tracker() noexcept
    {
        return m_ping_tracker;
    }

    /**
     * @brief Returns the pending window delta from an unapplied INITIAL_WINDOW_SIZE change.
     * @return the delta — zero once it's been consumed and applied to open streams.
     */
    [[nodiscard]] const std::int32_t& get_delta_window_on_settings() const noexcept
    {
        return m_delta_window_on_settings;
    }

private:
    telemetry::Telemetry* m_telemetry{nullptr};
    // SETTINGS_HEADER_TABLE_SIZE (0x1)
    // Maximum size of the HPACK dynamic table the sender is willing to use.
    // Default: 4096.  No upper bound specified by the RFC.
    std::uint32_t m_header_table_size{DEFAULT_HEADER_TABLE_SIZE};

    // SETTINGS_ENABLE_PUSH (0x2)
    // Whether the remote peer may send PUSH_PROMISE frames.
    // Default: true (1).  Valid values: 0 or 1 only.
    bool m_enable_push{true};

    // SETTINGS_MAX_CONCURRENT_STREAMS (0x3)
    // Maximum number of streams the sender allows the remote to open simultaneously.
    // Default: no limit (represented as max uint32).  RFC says treat as "initially
    // infinite" but we advertise 100 as a practical server-side limit.
    std::uint32_t m_max_concurrent_streams{100};

    // SETTINGS_INITIAL_WINDOW_SIZE (0x4)
    // Initial flow-control window size for new streams.
    // Default: 65535.  Max: 2^31-1.  Sending > max is a FLOW_CONTROL_ERROR.
    std::uint32_t m_initial_window_size{DEFAULT_INITIAL_WINDOW_SIZE};

    // SETTINGS_MAX_FRAME_SIZE (0x5)
    // Maximum frame payload size the sender is willing to receive.
    // Default: 16384 (2^14).  Valid range: [16384, 2^24-1].
    std::uint32_t m_max_frame_size{MIN_FRAME_SIZE};

    // SETTINGS_MAX_HEADER_LIST_SIZE (0x6)
    // Advisory limit on the total size of header fields the sender will accept.
    // Default: unlimited (represented as max uint32).
    std::uint32_t m_max_header_list_size;


    SettingsState m_state{SettingsState::UNACKNOWLEDGED};

    std::uint32_t m_last_stream_id{MAX_CONNECTED_STREAMS};

    io::extension::ping::PingTracker m_ping_tracker;

    std::int32_t m_delta_window_on_settings{0};

    // Vendor/extension setting id/value pairs attached to this instance. On a decoded remote
    // instance: the ids apply() didn't recognize (read by on_remote_settings dispatch). On the
    // local instance: add_local_setting_override() entries (emitted by WriteSettingsAdaptor).
    // No instance is ever both, so one vector serves both directions.
    std::vector<std::pair<std::uint16_t, std::uint32_t>> m_vendor_settings;
};

class ReadSettingsAdaptor : public std::ranges::range_adaptor_closure<ReadSettingsAdaptor>
{
public:
    /**
     * @brief Binds the telemetry service used by the freshly decoded settings.
     * @param telemetry service instance for the decoded settings.
     */
    explicit constexpr ReadSettingsAdaptor(telemetry::Telemetry& telemetry) :
        m_telemetry{&telemetry}
    {
    }

    /**
     * @brief Decodes a SETTINGS payload into a fresh `Settings`, one 6-byte pair at a time.
     * @note A trailing partial chunk that isn't a full 6 bytes is silently dropped.
     * @tparam R a viewable range of the raw SETTINGS payload bytes.
     * @param data the payload to decode.
     * @return a fresh `Settings` with every well-formed 6-byte pair applied.
     * @throws error::http::ConnectionError if `Settings::apply()` rejects any pair.
     */
    template<std::ranges::viewable_range R>
    Settings operator()(R&& data) const
    {
        // Slice into 6-byte pairs, drop any trailing partial chunk, decode each into
        // (id, value), then fold every pair onto a fresh Settings via apply().
        return std::ranges::fold_left(
            std::forward<R>(data) | std::views::chunk(6) |
                std::views::filter(
                    [](auto&& chunk)
                    {
                        return std::ranges::distance(chunk) == 6;
                    }
                ) |
                std::views::transform(
                    [](auto&& chunk)
                    {
                        return std::pair{
                            chunk | std::views::take(2) |
                                io::shared_codec::endian::ReadBigEndianAdaptor<std::uint16_t>{},
                            chunk | std::views::drop(2) | std::views::take(4) |
                                io::shared_codec::endian::ReadBigEndianAdaptor<>{}
                        };
                    }
                ),
            Settings{*m_telemetry},
            [](Settings acc, auto&& pair)
            {
                acc.apply(pair.first, pair.second);
                return acc;
            }
        );
    }

private:
    telemetry::Telemetry* m_telemetry{nullptr};
};

class WriteSettingsAdaptor : public std::ranges::range_adaptor_closure<WriteSettingsAdaptor>
{
public:
    /**
     * @brief Stores the settings instance to encode.
     * @warning Stored by reference; the settings must outlive this adaptor.
     * @param settings the settings to encode.
     */
    explicit constexpr WriteSettingsAdaptor(Settings& settings) :
        m_settings{settings}
    {
    }

    /**
     * @brief Encodes only the settings that differ from spec defaults, as 6-byte pairs.
     * @note ENABLE_PUSH is the odd one out: emitted only when disabled, since `true` is default.
     * @tparam R a viewable range this appends the encoded settings bytes onto.
     * @param range the range to append the encoded settings onto.
     * @return `range` followed by the encoded non-default settings, concatenated.
     */
    template<std::ranges::viewable_range R>
    auto operator()(R&& range) const
    {
        std::vector<std::byte> settings_bytes;

        // Small local helper, lowkey does all the heavy lifting — encodes one id/value pair and
        // appends it to the running buffer.
        auto emit = [&](const std::uint16_t SETTING_ID, const std::uint32_t VALUE)
        {
            auto entry =
                std::views::empty<std::byte> |
                io::shared_codec::endian::WriteBigEndianAdaptor<std::uint16_t>{SETTING_ID} |
                io::shared_codec::endian::WriteBigEndianAdaptor<std::uint32_t>{VALUE} |
                std::ranges::to<std::vector<std::byte>>();

            settings_bytes.insert(settings_bytes.end(), entry.begin(), entry.end());
        };

        // Every field below only gets emitted when it diverges from its spec default — keeps
        // the outgoing SETTINGS frame lean instead of always sending all six.
        if (m_settings.get().get_header_table_size() != DEFAULT_HEADER_TABLE_SIZE) {
            emit(0x1, m_settings.get().get_header_table_size());
        }

        // ENABLE_PUSH is the odd one out — true is the default, so only emit when it's off.
        if (!m_settings.get().get_enable_push()) {
            emit(0x2, 0);
        }

        if (m_settings.get().get_max_concurrent_streams() !=
            std::numeric_limits<std::uint32_t>::max()) {
            emit(0x3, m_settings.get().get_max_concurrent_streams());
        }

        if (m_settings.get().get_initial_window_size() != DEFAULT_INITIAL_WINDOW_SIZE) {
            emit(0x4, m_settings.get().get_initial_window_size());
        }

        if (m_settings.get().get_max_frame_size() >= MIN_FRAME_SIZE) {
            emit(0x5, m_settings.get().get_max_frame_size());
        }

        if (m_settings.get().get_max_header_list_size() !=
            std::numeric_limits<std::uint32_t>::max()) {
            emit(0x6, m_settings.get().get_max_header_list_size());
        }

        // Vendor/extension overrides registered via add_local_setting_override() go out after
        // the six spec fields — this is how an extension's on_local_settings() mutation (e.g.
        // RFC 8441's SETTINGS_ENABLE_CONNECT_PROTOCOL) actually reaches the wire.
        for (const auto& [setting_id, value]: m_settings.get().get_vendor_settings()) {
            emit(setting_id, value);
        }

        return std::views::concat(std::forward<R>(range), std::move(settings_bytes));
    }

private:
    std::reference_wrapper<Settings> m_settings;
};

} // namespace io::layer::http2
