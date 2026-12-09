module;
#include <stdexcept>
export module interfaces:protocol;

import std;
import shared;
import :client;
import :io;

export namespace interfaces {

// Dispatch function: called by the protocol layer for each fully-received request.
// Protocol implementations call this once per request/response pair.

template<typename T>
concept ServerConcept = requires(
    T server,
    shared::SendCallback&& send,
    shared::CloseCallback&& close,
    void* router_ctx
) {
    { server.on_connect(std::move(send), std::move(close)) } -> std::same_as<shared::ReadCallback>;
    { server.build(router_ctx) } -> std::same_as<void>;
};

template<typename T>
concept ClientConcept =
    std::constructible_from<T, io::ReceiveDispatchFn&&> && requires(
                                                               T client,
                                                               shared::SendCallback&& send,
                                                               shared::CloseCallback&& close,
                                                               void* router_ctx
                                                           ) {
        {
            client.on_connect(std::move(send), std::move(close))
        } -> std::same_as<shared::ReadCallback>;
        { client.on_send() } -> std::same_as<io::SendDispatchFn>;
    };

// Interface for io-layer protocol plugins.
// Each protocol implementation controls transport binding
// (host, port, TLS, threads) and per-connection data handling.
template<ServerConcept Server>
class IProtocol
{
public:
    /**
     * @brief Defaulted virtual dtor; protocol plugins clean up through the base pointer.
     */
    virtual ~IProtocol() = default;
    IProtocol() = default;
    IProtocol(const IProtocol&) = delete;
    IProtocol& operator=(const IProtocol&) = delete;
    IProtocol(IProtocol&&) = delete;
    IProtocol& operator=(IProtocol&&) = delete;

    /**
     * @brief Which protocol this is: http/1.1, h2, ws, whatever it calls itself.
     * @return the protocol's name.
     */
    [[nodiscard]] virtual std::string_view get_protocol_name() const noexcept = 0;
    /**
     * @brief The host this protocol binds to when standing up a server.
     * @return the bind host string.
     */
    [[nodiscard]] virtual std::string_view get_bind_host() const noexcept = 0;
    /**
     * @brief The port this protocol binds to when standing up a server.
     * @return the bind port.
     */
    [[nodiscard]] virtual std::uint16_t get_bind_port() const noexcept = 0;
    /**
     * @brief The TLS cert this protocol serves with, if it does TLS at all.
     * @return cert path or contents, implementer's choice.
     */
    [[nodiscard]] virtual std::string_view get_tls_cert() const noexcept = 0;
    /**
     * @brief The TLS key this protocol serves with, if it does TLS at all.
     * @return key path or contents, implementer's choice.
     */
    [[nodiscard]] virtual std::string_view get_tls_key() const noexcept = 0;

    /**
     * @brief Returns a fresh `Server` so the caller can start accepting connections.
     * @warning The default throws: no server, no fallback, no quiet no-op.
     * @return heap-allocated server instance for this protocol.
     * @throws std::runtime_error if the concrete protocol never overrode this.
     */
    [[nodiscard]] virtual std::unique_ptr<Server> get_server()
    {
        throw std::runtime_error("IServer not implemented for this protocol");
    };

    /**
     * @brief Returns a fresh `IClient` that dispatches received data through `dispatch_fn`.
     * @warning The default throws; do not call it on a protocol without client support.
     * @param dispatch_fn called for every received request or response.
     * @return heap-allocated client instance for this protocol.
     * @throws std::runtime_error if the concrete protocol never overrode this.
     */
    // FIXME(clang-tidy): cppcoreguidelines-rvalue-reference-param-not-moved — default impl
    // throws and never touches `dispatch_fn`; every override's signature must match this one
    // exactly for dispatch, so the param can't be dropped or changed.
    [[nodiscard]] virtual std::unique_ptr<IClient> get_client(io::ReceiveDispatchFn&& dispatch_fn)
    { // NOLINT(cppcoreguidelines-rvalue-reference-param-not-moved) —
      // signature must match every override for virtual dispatch
        throw std::runtime_error("IClient not implemented for this protocol");
    };

    // Default no-op for protocols that build internally via build().
    /**
     * @brief Wires the dispatch fn for protocols that do not build it internally.
     * @note The default is a deliberate no-op; protocols handling dispatch in `build()` skip it.
     * @param dispatch_fn the dispatch fn to wire in.
     */
    // FIXME(clang-tidy): cppcoreguidelines-rvalue-reference-param-not-moved — intentional
    // default no-op; every override's signature must match this one exactly for dispatch.
    virtual void set_dispatch(io::ReceiveDispatchFn&& dispatch_fn) {
    } // NOLINT(cppcoreguidelines-rvalue-reference-param-not-moved) — signature must match every
      // override for virtual dispatch
};

using HandlerFn = std::function<void(io::IRequest&, io::IResponse&, std::function<void()> send)>;

using NextFn = std::move_only_function<
    void(io::IRequest&, io::IResponse&, std::function<void()> send) noexcept>;

using MiddlewareFn = void (*)(io::IRequest&, io::IResponse&, NextFn&&, std::function<void()> send);

} // namespace interfaces
