module;
#include <stdexcept>
export module io_layer_http2:client_flow;

import std;
import shared;
import telemetry;
import :extension;
import :handshake;
import :session;
import :request;


export namespace io::layer::http2 {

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
        interfaces::io::ReceiveDispatchFn dispatch = {},
        telemetry::TelemetryRef telemetry = {}
    ) :
        m_telemetry{telemetry},
        m_session{
            std::move(on_send),
            std::move(close),
            extension_registry,
            std::move(dispatch),
            false,
            m_telemetry
        },
        m_handshake{
            m_session.get_local_settings(),
            [this](::io::buffering::BufferNode&& node)
            {
                m_session.send_node(std::move(node));
            },
            m_telemetry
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
            m_telemetry.debug("http2/client/flow", "handshake");

            // Client sends the preface, no waiting on the peer to confirm — synchronous and done.
            m_handshake.process(m_session.get_extension_registry());

            m_telemetry.debug("http2/client/flow", "handshake ok");

            // Steady-state read callback for everything that comes back after the handshake.
            return [this](::io::buffering::BufferReader& view)
            {
                m_telemetry.debug("http2/client/flow", "rx {} bytes", view.size());
                if (!view.empty()) {
                    m_telemetry.debug("http2/client/flow", "dispatch to session");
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
    telemetry::TelemetryRef m_telemetry;
    Session m_session;
    Handshake<false> m_handshake;
};

} // namespace io::layer::http2
