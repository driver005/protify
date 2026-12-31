module;
#include <ranges>
export module io_layer_http2:handshake;

import std;
import io_types;
import io_buffering;
import telemetry;
import :extension;
import :consts;
import :settings;
import :frame;

export namespace io::layer::http2 {

enum class HandshakeState : std::uint8_t
{
    AWAITING_PREFACE,
    PREFACE_RECEIVED,
    PREFACE_ERROR,
    COMPLETED
};

template<bool IsServer = true>
class Handshake
{
public:
    /**
     * @brief Binds the handshake to the local settings and to a callback that flushes bytes.
     * @param settings the local `Settings` to advertise; read and written by `send_handshake()`.
     * @param submiter callback that actually pushes the built handshake bytes out.
     */
    Handshake(Settings& settings, shared::SendCallback submiter, telemetry::Telemetry& telemetry) :
        m_telemetry{&telemetry},
        m_local_settings{settings},
        m_submiter{std::move(submiter)}
    {
    }

    /**
     * @brief Server-side step: sends local SETTINGS (idempotent), then checks the preface.
     * @note Only the `IsServer` instantiation gets this overload; the client one covers the rest.
     * @param view the bytes received so far, checked against `HTTP2_CONNECTION_PREFACE`.
     * @param extension_registry forwarded to `send_handshake()` for extension SETTINGS overrides.
     * @return `AWAITING_PREFACE`, `COMPLETED` (preface consumed off `view`), or `PREFACE_ERROR`.
     */
    HandshakeState
    process(::io::buffering::BufferReader& view, HttpExtensionRegistry& extension_registry)
        requires IsServer
    {
        m_telemetry->debug("http2/handshake", "process size={}", view.size());
        // Fire our own SETTINGS frame first (no-op after the first call thanks to the guard).
        send_handshake(extension_registry);

        // Then check whatever bytes have come in against the expected preface.
        return is_valid_preface(view);
    }

    /**
     * @brief Client-side step: sends the preface plus SETTINGS, declares itself done, no waiting.
     * @note Only enabled for `!IsServer`; mutually exclusive with the server overload.
     * @param extension_registry forwarded to `send_handshake()` for extension SETTINGS overrides.
     * @return always `COMPLETED` — this side has nothing to wait for.
     */
    HandshakeState process(HttpExtensionRegistry& extension_registry)
        requires(!IsServer)
    {
        m_telemetry->debug("http2/handshake", "process");
        // Client's only job is to send its SETTINGS (with preface prepended) — no receive side.
        send_handshake(extension_registry);

        // Nothing to wait on from here — client handshake is done the moment bytes go out.
        return HandshakeState::COMPLETED;
    }

private:
    /**
     * @brief Compares `view`'s leading bytes to the fixed 24-byte preface, consuming them on match.
     * @param view the bytes received so far.
     * @return `AWAITING_PREFACE` (too few bytes), `COMPLETED` (consumed), or `PREFACE_ERROR`.
     */
    HandshakeState is_valid_preface(::io::buffering::BufferReader& view) const
    {
        const auto& preface = HTTP2_CONNECTION_PREFACE;
        // Not enough bytes buffered yet to even compare — nothing to do but wait for more.
        if (view.size() < preface.size()) {
            m_telemetry->debug(
                "http2/handshake",
                "awaiting preface rx={} need={}",
                view.size(),
                preface.size()
            );

            return HandshakeState::AWAITING_PREFACE;
        }

        // Got enough bytes — compare the leading window against the fixed preface constant.
        if (std::ranges::equal(preface, view | std::views::take(preface.size()))) {
            m_telemetry->debug("http2/handshake", "valid preface");

            // Match — consume those bytes off the view so they don't get reprocessed as a
            // frame.
            view.consume(preface.size());
            return HandshakeState::COMPLETED;
        }

        // Bytes are there but don't match — this connection's cooked, straight PREFACE_ERROR.
        m_telemetry->warning("http2/handshake", "invalid preface");
        m_telemetry->event("http2.handshake.invalid_preface");
        return HandshakeState::PREFACE_ERROR;
    }

    /**
     * @brief Sends the initial SETTINGS frame; the client also prepends the connection preface.
     * @warning The `m_sent_settings` guard is load-bearing: without it, retries double-send.
     * @param extension_registry given a chance to mutate local settings before serialization.
     */
    void send_handshake(HttpExtensionRegistry& extension_registry)
    {
        // Guard clause — already sent once, and server-side this can get called again on every
        // partial-preface retry, so bail here or we'd double-send SETTINGS.
        if (m_sent_settings) {
            m_telemetry->debug("http2/handshake", "settings already sent");

            return;
        }

        m_telemetry->debug("http2/handshake", "send settings");

        // Give every extension a chance to mutate the outgoing local settings (e.g. add RFC
        // 8441's SETTINGS_ENABLE_CONNECT_PROTOCOL via local.add_local_setting_override(...))
        // before they're serialized. No-op if no extensions are registered. Runs once per
        // connection thanks to the m_sent_settings guard above.
        extension_registry.for_each(
            [&](auto& extension)
            {
                extension->on_local_settings(m_local_settings.get());
            }
        );

        // Serialize the local settings into a SETTINGS frame payload first.
        auto payload = std::views::empty<std::byte> | WriteSettingsAdaptor{m_local_settings.get()} |
                       std::ranges::to<std::vector<std::byte>>();

        auto frame = FrameBuilder<types::FrameRole::SENDER>{*m_telemetry}
                         .add_type(types::FrameType::SETTINGS)
                         .add_flags(0)
                         .add_stream_id(0)
                         .add_payload(payload)
                         .build();

        // Client needs the connection preface bytes prepended ahead of the frame; server just
        // sends the SETTINGS frame on its own since the client already handled the preface.
        if constexpr (!IsServer) {
            auto size = HTTP2_CONNECTION_PREFACE.size() + frame.get_size();
            auto adaptor = WriteFrameBuilderAdaptor{
                std::move(frame),
                m_local_settings.get().get_max_frame_size()
            };
            auto node = std::span{HTTP2_CONNECTION_PREFACE} | adaptor |
                        std::ranges::to<::io::buffering::BufferNode>(size);
            m_submiter(std::move(node));
        } else {
            auto size = frame.get_size();
            auto adaptor = WriteFrameBuilderAdaptor{
                std::move(frame),
                m_local_settings.get().get_max_frame_size()
            };
            auto node = std::views::empty<std::byte> | adaptor |
                        std::ranges::to<::io::buffering::BufferNode>(size);
            m_submiter(std::move(node));
        }

        // Mark sent so any later calls this session short-circuit at the guard above.
        m_sent_settings = true;
    }

    telemetry::Telemetry* m_telemetry{nullptr};
    std::reference_wrapper<Settings> m_local_settings;
    shared::SendCallback m_submiter;
    bool m_sent_settings{false};
};
} // namespace io::layer::http2
