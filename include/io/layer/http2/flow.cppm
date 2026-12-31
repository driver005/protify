module;
#include <stdexcept>
export module io_layer_http2:flow;

import std;
import shared;
import telemetry;
import :extension;
import :handshake;
import :session;
import :request;

export namespace io::layer::http2 {

class ServerFlow
{
public:
    /**
     * @brief Wires a server-side flow: `Session`, then a `Handshake` that submits via the session.
     * @param send callback the session uses to push bytes out to the transport.
     * @param close callback the session calls to tear the connection down.
     * @param extension_registry the process's `HttpExtensionRegistry`, forwarded into `Session`.
     * @param dispatch request/response dispatch hook, forwarded into the `Session`.
     */
    ServerFlow(
        ::shared::SendCallback send,
        ::shared::CloseCallback close,
        HttpExtensionRegistry& extension_registry,
        telemetry::Telemetry& telemetry,
        interfaces::io::ReceiveDispatchFn dispatch = {}
    ) :
        m_telemetry{&telemetry},
        m_session{
            std::move(send),
            std::move(close),
            extension_registry,
            *m_telemetry,
            std::move(dispatch),
            true
        },
        m_handshake{
            m_session.get_local_settings(),
            [this](::io::buffering::BufferNode&& node)
            {
                m_session.send_node(std::move(node));
            },
            *m_telemetry
        }
    {
    }

    ServerFlow(const ServerFlow&) = delete;
    ServerFlow& operator=(const ServerFlow&) = delete;
    ServerFlow(ServerFlow&&) = delete;
    ServerFlow& operator=(ServerFlow&&) = delete;

    /**
     * @brief Tears the session down: GOAWAY, then the close callback that closes the socket.
     * @param code the GOAWAY error code to report; defaults to a clean shutdown.
     */
    void close(error::http::Http2ErrorCode code = error::http::Http2ErrorCode::NO_ERROR_CODE)
    {
        if (m_closed) {
            return;
        }
        m_closed = true;
        m_session.close(code);
    }

    /**
     * @brief Builds the transport read callback: preface first, then frames into the session.
     * @warning A bad preface closes with PROTOCOL_ERROR; a short one just waits for more.
     * @return the read callback, bound to `this`, ready to hand off to the transport.
     */
    ::shared::ReadCallback on_read()
    {
        return [this](::io::buffering::BufferReader& view)
        {
            m_telemetry->debug("http2/server/flow", "rx {} bytes", view.size());

            // Preface handshake hasn't wrapped up yet — feed these bytes into it instead of
            // treating them as frame data.
            if (!m_handshake_completed) {
                m_telemetry->debug("http2/server/flow", "handshake");
                auto result = m_handshake.process(view, m_session.get_extension_registry());
                if (result == HandshakeState::COMPLETED) {
                    // Preface matched, flip the flag so future calls skip straight to framing.
                    m_telemetry->debug("http2/server/flow", "handshake ok");
                    m_handshake_completed = true;
                } else if (result == HandshakeState::PREFACE_ERROR) {
                    // Bad preface — kill the connection and don't touch whatever's left in view.
                    m_telemetry->error("http2/server/flow", "invalid preface");
                    m_telemetry->event("http2.flow.invalid_preface");
                    close(error::http::Http2ErrorCode::PROTOCOL_ERROR);
                    return;
                } else {
                    // Still incomplete, just need more bytes — bail quietly and wait for next
                    // call.
                    return;
                }
            }

            // Handshake's locked in (or already was) — anything left in view is real frame
            // bytes, hand it off to the session.
            if (!view.empty()) {
                m_telemetry->debug("http2/server/flow", "dispatch to session");
                m_session.receive(view);
            }
        };
    }

    /**
     * @brief Whether the connection has nothing left to send and no active streams.
     * @return true if the connection is finished and can be closed.
     */
    [[nodiscard]] bool is_idle() noexcept
    {
        return m_session.is_idle();
    }

private:
    telemetry::Telemetry* m_telemetry{nullptr};
    Session m_session;
    Handshake<true> m_handshake;
    bool m_handshake_completed{false};
    bool m_closed{false};
};

class ClientFlow
{
public:
    using OnConnectCallback = std::function<::shared::ReadCallback()>;

    /**
     * @brief Wires a client-side flow, same shape as `ServerFlow`'s ctor.
     * @param on_send callback the session uses to push bytes out to the transport.
     * @param close callback the session calls to tear the connection down.
     * @param extension_registry the process's `HttpExtensionRegistry`, forwarded into `Session`.
     * @param dispatch request/response dispatch hook, forwarded into the `Session`.
     */
    ClientFlow(
        ::shared::SendCallback on_send,
        ::shared::CloseCallback close,
        HttpExtensionRegistry& extension_registry,
        telemetry::Telemetry& telemetry,
        interfaces::io::ReceiveDispatchFn dispatch = {}
    ) :
        m_telemetry{&telemetry},
        m_session{
            std::move(on_send),
            std::move(close),
            extension_registry,
            *m_telemetry,
            std::move(dispatch),
            false
        },
        m_handshake{
            m_session.get_local_settings(),
            [this](::io::buffering::BufferNode&& node)
            {
                m_session.send_node(std::move(node));
            },
            *m_telemetry
        }
    {
    }

    ClientFlow(const ClientFlow&) = delete;
    ClientFlow& operator=(const ClientFlow&) = delete;
    ClientFlow(ClientFlow&&) = delete;
    ClientFlow& operator=(ClientFlow&&) = delete;

    /**
     * @brief Builds the on-connect callback: fires the client handshake, returns the read callback.
     * @note No completed-flag gating here; the client handshake is fire-and-forget synchronous.
     * @return a callback that runs the handshake and hands back the steady-state read callback.
     */
    OnConnectCallback on_connect()
    {
        return [this]()
        {
            m_telemetry->debug("http2/client/flow", "handshake");

            // Client sends the preface, no waiting on the peer to confirm — synchronous and done.
            m_handshake.process(m_session.get_extension_registry());

            m_telemetry->debug("http2/client/flow", "handshake ok");

            // Steady-state read callback for everything that comes back after the handshake.
            return [this](::io::buffering::BufferReader& view)
            {
                m_telemetry->debug("http2/client/flow", "rx {} bytes", view.size());
                if (!view.empty()) {
                    m_telemetry->debug("http2/client/flow", "dispatch to session");
                    m_session.receive(view);
                }
            };
        };
    }

    /**
     * @brief Sends a request; stream assignment and HEADERS/DATA framing live in `Session::send()`.
     * @param request the request to send; the session tags it with a fresh client stream id.
     * @return the assigned stream id — the response-correlation key.
     */
    std::uint32_t sender(HttpRequest& request)
    {
        m_session.send(request);
        return request.get_stream_id();
    }

    /**
     * @brief Whether the connection has nothing left to send and no active streams.
     * @return true if the session is idle.
     */
    [[nodiscard]] bool is_idle() noexcept
    {
        return m_session.is_idle();
    }

private:
    telemetry::Telemetry* m_telemetry{nullptr};
    Session m_session;
    Handshake<false> m_handshake;
};

} // namespace io::layer::http2
