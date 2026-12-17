module;
// TODO: Remove if std module is fixed i can not switch to libc++ for now so this is really killing
// me
#include <ranges>

export module io_layer_http2:settings_value;

import std;
import io_types;
import io_extension_ping;
import error;
import io_base_compressions;
import shared;
import telemetry;
import :consts;
import :frame;


export import :settings_state;

export namespace io::layer::http2 {

class Settings
{
public:
    /**
     * @brief Builds a settings set at RFC 9113 defaults: 4096 table, push on, 100 streams.
     * @note Max header list size starts unlimited (`uint32` max), not a spec default.
     */
    explicit Settings(telemetry::TelemetryRef telemetry = {}) :
        m_telemetry{telemetry},
        m_max_header_list_size{std::numeric_limits<std::uint32_t>::max()}
    {
        m_telemetry.debug("http2/settings", "init state={}", m_state);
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
                    m_telemetry.debug("http2/settings", "HEADER_TABLE_SIZE={}", value);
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
                    m_telemetry.debug("http2/settings", "ENABLE_PUSH={}", value);
                    m_enable_push = (value == 1);
                    return;
                }
            case 0x3:
                {
                    m_telemetry.debug("http2/settings", "MAX_CONCURRENT_STREAMS={}", value);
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
                    m_telemetry.debug("http2/settings", "INITIAL_WINDOW_SIZE={}", value);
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
                    m_telemetry.debug("http2/settings", "MAX_FRAME_SIZE={}", value);
                    m_max_frame_size = value;
                    return;
                }
            case 0x6:
                {
                    m_telemetry.debug("http2/settings", "MAX_HEADER_LIST_SIZE={}", value);
                    m_max_header_list_size = value;
                    return;
                }
            default:
                m_telemetry.debug(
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
        m_telemetry.debug("http2/settings", "apply_all from decoded settings");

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
        m_telemetry.debug("http2/settings", "vendor setting id={} value={}", setting_id, value);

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
    [[nodiscard]] FrameBuilder<types::FrameRole::SENDER> generate_ack(
        telemetry::TelemetryRef telemetry = {}
    ) const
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
        m_telemetry.debug("http2/settings", "last_stream_id={}", stream_id);

        m_last_stream_id = stream_id;
    }

    /**
     * @brief Stores the pending send-window delta from an INITIAL_WINDOW_SIZE change.
     * @note Applied to every open stream once the carrying SETTINGS frame is ACKed.
     * @param delta the signed window delta to store — negative if the window shrank.
     */
    void set_delta_window_on_settings(const std::int32_t& delta) noexcept
    {
        m_telemetry.debug("http2/settings", "delta_window={}", delta);

        m_delta_window_on_settings = delta;
    }

    /**
     * @brief Sets the settings-exchange state.
     * @param state the state to store.
     */
    void set_state(const SettingsState& state) noexcept
    {
        m_telemetry.debug("http2/settings", "state={}", state);

        m_state = state;
    }

    /**
     * @brief Bumps and returns the next stream id, stepping by 2 to keep parity.
     * @note Not `Session::next_client_stream()`; this is the low-level id bumper only.
     * @return the newly bumped stream id.
     */
    std::uint32_t next_stream_id() noexcept
    {
        m_telemetry.debug("http2/settings", "next stream id={}", m_last_stream_id + 2);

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
    telemetry::TelemetryRef m_telemetry;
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

} // namespace io::layer::http2
