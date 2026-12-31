export module io_base_engine:flow_socket_sync;

import std;
import telemetry;
import contract;
import :sonic;
import io_buffering;
import io_base_leverage;
import :flow_sender;
import :flow_receiver;
import interfaces;
import shared;
import hashmap;
import utils_errno_translator;

export namespace io::base::flow::sync {

using Leverager = leverage::Leverager<leverage::Context>;

template<socket::Protocol Protocol>
class ServerBaseSocket : public shared::HandlerBase
{
public:
    using OnAcceptCallback = std::move_only_function<void(socket::Socket<Protocol>)>;

    /**
     * @brief Builds a server-side base socket; bind and listen come later.
     * @param end endpoint to bind and listen on.
     * @param leverager leverager backing this socket.
     */
    ServerBaseSocket(
        socket::Endpoint end,
        Leverager& leverager,
        telemetry::Telemetry& telemetry
    ) :
        m_socket{socket::Socket<Protocol, true>{
            std::move(end),
            telemetry,
            std::ref(leverager)
        }},
        m_telemetry{&telemetry} {};

    /** @brief Default destructor; `on_released()` closes the socket. */
    ~ServerBaseSocket() override = default;

    /** @brief Deleted; sockets are not copyable. */
    ServerBaseSocket(const ServerBaseSocket&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    ServerBaseSocket& operator=(const ServerBaseSocket&) = delete;

    /**
     * @brief Steals socket, callback, and closed flag.
     * @param other socket moved from.
     */
    ServerBaseSocket(ServerBaseSocket&& other) noexcept :
        m_socket{std::move(other.m_socket)},
        m_on_accept{std::move(other.m_on_accept)},
        m_cert_path{std::move(other.m_cert_path)},
        m_key_path{std::move(other.m_key_path)},
        m_closed{other.m_closed},
        m_telemetry{other.m_telemetry}
    {
    }

    /**
     * @brief Move-assign, guarding self-assignment.
     * @param other socket moved from.
     * @return `*this`.
     */
    ServerBaseSocket& operator=(ServerBaseSocket&& other) noexcept
    {
        // Guard self-assignment, then steal every bit of `other`'s state.
        if (this != &other) {
            m_socket = std::move(other.m_socket);
            m_on_accept = std::move(other.m_on_accept);
            m_cert_path = std::move(other.m_cert_path);
            m_key_path = std::move(other.m_key_path);
            m_closed = other.m_closed;
            m_telemetry = other.m_telemetry;
        }
        return *this;
    };

    /**
     * @brief Points TLS at these files instead of the defaults.
     * @param cert_path PEM certificate chain path.
     * @param key_path PEM private key path.
     */
    void set_certificate(std::string cert_path, std::string key_path)
    {
        m_cert_path = std::move(cert_path);
        m_key_path = std::move(key_path);
    }

    /**
     * @brief Sets the accept callback.
     * @param on_accept accept callback.
     */
    void add_on_accept(OnAcceptCallback on_accept) &
    {
        m_on_accept = std::move(on_accept);
    }

    /**
     * @brief Validates the accept callback and starts the socket.
     * @throws std::runtime_error if the callback is unset.
     */
    void build() &
    {
        // Accept callback's mandatory before this socket can do anything useful.
        if (!m_on_accept) {
            throw std::runtime_error(
                "OnAccept callback must be set before building the ServerBaseSocket"
            );
        }
        // Callback confirmed — go through the full bind/listen/TLS bring-up sequence.
        start();
    }

    /**
     * @brief Brings the server up: ALPN, non-blocking, bind, listen, TLS.
     * @warning Cert and key paths are still hardcoded here.
     */
    void start()
    {
        // Advertise h2 over ALPN, then flip non-blocking before touching the socket further.
        m_socket.add_alpn_proto("h2");
        m_socket.set_non_blocking();
        // Bind + listen to actually start accepting connections.
        m_socket.bind(true);
        m_socket.listen();
        // Generate then immediately load the TLS cert/key pair the handshake will need. The
        // generator no-ops when both files already exist, so configured material is loaded as-is.
        m_socket.generate_certificate(m_cert_path, m_key_path);
        m_socket.load_certificate(m_cert_path, m_key_path);
    }

    /** @brief Marks the socket closed, making `resume()` a no-op. */
    void set_closed()
    {
        m_closed = true;
    }

    /**
     * @brief Blocks on an accept and forwards new connections.
     * @note An empty accept result is silently dropped.
     */
    void accept()
    {
        // Blocks waiting for a connection — an empty/falsy result just means nothing landed.
        socket::Socket<Protocol> accepted_socket = m_socket.sync_accept();
        if (accepted_socket) {
            // Got one — flip it non-blocking and hand it off to the accept callback.
            m_telemetry->debug(
                "io/socket",
                "accepted {} from {}",
                m_socket.get_endpoint().to_string(),
                accepted_socket.get_endpoint().to_string()
            );
            accepted_socket.set_non_blocking();
            m_on_accept(std::move(accepted_socket));
        }
    }

    /**
     * @brief Runs `accept()` while open.
     * @return true when open, false when closed.
     */
    bool resume()
    {
        // Closed listening socket never resumes.
        if (m_closed) {
            m_telemetry->warning(
                "io/socket",
                "endpoint {} closed, cannot resume",
                m_socket.get_endpoint().to_string()
            );
            m_telemetry->event(
                "io.socket.closed_cannot_resume",
                {{"endpoint", m_socket.get_endpoint().to_string()}}
            );
            return false;
        }
        // Still open — try accepting a connection.
        accept();
        return true;
    }

    /**
     * @brief Returns the handler's display name.
     * @return `"ServerBaseSocket - Sync"`.
     */
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "ServerBaseSocket - Sync";
    }

    /**
     * @brief Builds the per-turn work callback.
     * @return resume-or-release callable.
     */
    shared::WorkerFunction on_execute() override
    {
        return [this]()
        {
            // Still open — keep accepting and stay scheduled. Closed — release for good.
            if (resume()) {
                shared::this_handler::shedule();
            } else {
                shared::this_handler::release();
            }
        };
    }

    /**
     * @brief Builds the release callback.
     * @return callback that closes the listening socket.
     */
    shared::ReleaseFunction on_released() noexcept override
    {
        return [this]() noexcept
        {
            m_socket.sync_close();
        };
    }

    /** @brief Returns the listening fd. */
    [[nodiscard]] const socket::SOCKET& get_fd() const noexcept
    {
        return m_socket.get().get_fd();
    }

    /** @brief Returns the listening fd. */
    socket::SOCKET& get_fd() noexcept
    {
        return m_socket.get().get_fd();
    }

    /** @brief Returns the bound endpoint. */
    [[nodiscard]] socket::Endpoint get_endpoint() const noexcept
    {
        return m_socket.get_endpoint();
    }

    /** @brief Returns the bound endpoint. */
    socket::Endpoint get_endpoint() noexcept
    {
        return m_socket.get_endpoint();
    }

    /** @brief Returns the endpoint most recently accepted. */
    socket::Endpoint get_recived_endpoint() noexcept
    {
        return m_socket.get_recived_endpoint();
    }

private:
    socket::Socket<Protocol, true> m_socket;
    OnAcceptCallback m_on_accept{nullptr};
    std::string m_cert_path{"./server.crt"};
    std::string m_key_path{"./server.key"};
    bool m_closed{false};
    telemetry::Telemetry* m_telemetry{nullptr};
};

template<socket::Protocol Protocol>
class ClientBaseSocket : public shared::HandlerBase
{
public:
    /**
     * @brief Builds a client-side base socket; connect comes later.
     * @param end endpoint to connect to.
     * @param leverager leverager backing this socket.
     */
    ClientBaseSocket(
        socket::Endpoint end,
        Leverager& leverager,
        telemetry::Telemetry& telemetry
    ) :
        m_socket{socket::Socket<Protocol, true>{
            std::move(end),
            telemetry,
            std::ref(leverager)
        }},
        m_telemetry{&telemetry} {};

    /** @brief Default destructor; `on_released()` closes the socket. */
    ~ClientBaseSocket() override = default;

    /** @brief Deleted; sockets are not copyable. */
    ClientBaseSocket(const ClientBaseSocket&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    ClientBaseSocket& operator=(const ClientBaseSocket&) = delete;

    /**
     * @brief Steals socket and closed flag.
     * @param other socket moved from.
     */
    ClientBaseSocket(ClientBaseSocket&& other) noexcept :
        m_socket{std::move(other.m_socket)},
        m_closed{other.m_closed},
        m_telemetry{other.m_telemetry}
    {
    }

    /**
     * @brief Move-assign, guarding self-assignment.
     * @param other socket moved from.
     * @return `*this`.
     */
    ClientBaseSocket& operator=(ClientBaseSocket&& other) noexcept
    {
        // Guard self-assignment, then steal `other`'s state.
        if (this != &other) {
            m_socket = std::move(other.m_socket);
            m_closed = other.m_closed;
            m_telemetry = other.m_telemetry;
        }
        return *this;
    };

    /** @brief Starts the client socket; no callback to validate. */
    void build() &
    {
        start();
    }

    /**
     * @brief Brings the client up: ALPN, TLS, sync connect, then non-blocking.
     * @warning A failed connect only logs; state stays half-connected.
     */
    void start()
    {
        // Advertise h2 and load the TLS cert/key pair before attempting to connect.
        m_socket.add_alpn_proto("h2");
        m_socket.generate_certificate("./server.crt", "server.key");
        m_socket.load_certificate("./server.crt", "server.key");
        // Attempt the sync connect — bail (silently, per the warning above) if it didn't land.
        auto connect_status = m_socket.sync_connect();
        if (connect_status.get_status() != socket::VALUES::VALID) {
            m_telemetry->error(
                "io/flow/client",
                "connect to {} failed",
                m_socket.get_endpoint().to_string()
            );
            m_telemetry->event(
                "io.flow.client.connect_failed",
                {{"endpoint", m_socket.get_endpoint().to_string()}}
            );
            return;
        }
        // Connected — only now flip non-blocking.
        m_socket.set_non_blocking();
    }

    /** @brief Marks the socket closed. */
    void set_closed()
    {
        m_closed = true;
    }

    /** @brief Returns the underlying fd. */
    [[nodiscard]] const socket::SOCKET& get_fd() const noexcept
    {
        return m_socket.get().get_fd();
    }

    /** @brief Returns the underlying fd. */
    socket::SOCKET& get_fd() noexcept
    {
        return m_socket.get().get_fd();
    }

    /** @brief Returns the target endpoint. */
    [[nodiscard]] socket::Endpoint get_endpoint() const noexcept
    {
        return m_socket.get_endpoint();
    }

    /** @brief Returns the target endpoint. */
    socket::Endpoint get_endpoint() noexcept
    {
        return m_socket.get_endpoint();
    }

    /** @brief Returns the endpoint most recently received on. */
    socket::Endpoint get_recived_endpoint() noexcept
    {
        return m_socket.get_recived_endpoint();
    }

private:
    socket::Socket<Protocol, true> m_socket;
    bool m_closed{false};
    telemetry::Telemetry* m_telemetry{nullptr};
};

template<socket::Protocol Protocol>
class ConnectorSocket : public shared::HandlerBase
{
public:
    using OnHandshakeComplete = std::function<void(socket::Socket<Protocol>)>;

    /**
     * @brief Wraps a connected socket that still needs its TLS handshake.
     * @param socket raw socket to handshake over.
     * @param on_success callback with the handshaked socket.
     */
    ConnectorSocket(
        socket::Socket<Protocol> socket,
        OnHandshakeComplete on_success,
        telemetry::Telemetry& telemetry
    ) :
        m_socket{std::move(socket)},
        m_on_success{std::move(on_success)},
        m_telemetry{&telemetry} {};

    /** @brief Default destructor; `on_released()` closes the socket. */
    ~ConnectorSocket() override = default;

    /** @brief Deleted; sockets are not copyable. */
    ConnectorSocket(const ConnectorSocket&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    ConnectorSocket& operator=(const ConnectorSocket&) = delete;

    /**
     * @brief Steals socket, success callback, and release hook.
     * @param other connector moved from.
     */
    ConnectorSocket(ConnectorSocket&& other) noexcept :
        m_socket{std::move(other.m_socket)},
        m_on_success{std::move(other.m_on_success)},
        m_on_released_extra{std::move(other.m_on_released_extra)},
        m_telemetry{other.m_telemetry}
    {
    }

    /**
     * @brief Move-assign, guarding self-assignment.
     * @param other connector moved from.
     * @return `*this`.
     */
    ConnectorSocket& operator=(ConnectorSocket&& other) noexcept
    {
        // Guard self-assignment, then steal `other`'s socket, callback, and release hook.
        if (this != &other) {
            m_socket = std::move(other.m_socket);
            m_on_success = std::move(other.m_on_success);
            m_on_released_extra = std::move(other.m_on_released_extra);
            m_telemetry = other.m_telemetry;
        }
        return *this;
    };

    enum class ConnectResult : std::uint8_t
    {
        SUCCESS,
        ERROR,
        IN_PROGRESS
    };

    // Controll if should reshedule
    /**
     * @brief Drives one step of the sync TLS handshake.
     * @return `SUCCESS` when done, `ERROR` on failure, `IN_PROGRESS` otherwise.
     */
    ConnectResult handshake()
    {
        // One step of the sync handshake — dispatch on where it landed this pass.
        socket::SocketStatus status = m_socket.sync_handshake();
        if (status.is_valid()) {
            // Done — hand the now-encrypted socket off and report success.
            m_telemetry->info("io/connector", "fd {} handshake ok", get_fd());
            m_on_success(std::move(m_socket));
            return ConnectResult::SUCCESS;
        }
        if (status.is_errored()) {
            // Hard failure — nothing more to try.
            m_telemetry->warning("io/connector", "fd {} handshake failed", get_fd());
            m_telemetry->event(
                "io.connector.handshake_failed",
                {{"fd", std::to_string(get_fd())}}
            );
            return ConnectResult::ERROR;
        }

        // Neither valid nor errored yet — needs another pass.
        m_telemetry->debug("io/connector", "fd {} handshake...", get_fd());
        return ConnectResult::IN_PROGRESS;
    }

    /**
     * @brief Returns the handler's display name.
     * @return `"ConnectorSocket - Sync"`.
     */
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "ConnectorSocket - Sync";
    }

    /**
     * @brief Builds the per-turn work callback, pumping the handshake.
     * @return work callable.
     */
    shared::WorkerFunction on_execute() override
    {
        return [this]()
        {
            // Pump one handshake step, then branch on how it went.
            auto result = handshake();
            if (result == ConnectResult::IN_PROGRESS) {
                // Not done — stay scheduled for another pass.
                shared::this_handler::shedule();
                return;
            }

            // Both SUCCESS and ERROR release the contract — release() is deferred (it just
            // flags and reschedules), so on_released() hasn't run yet and still needs `this`
            // alive. Without this, SUCCESS never released its contract slot at all — a smaller,
            // non-fatal leak (nothing spins on it, but it's never reclaimed either) left over
            // from before.
            shared::this_handler::release();
        };
    }

    /**
     * @brief Builds the release callback; the hook destroys `this`.
     * @warning The release hook must stay last; nothing may touch `this` after it.
     * @return release callback.
     */
    shared::ReleaseFunction on_released() noexcept override
    {
        return [this]() noexcept
        {
            if (m_on_released_extra) {
                m_on_released_extra();
            }
        };
    }

    /**
     * @brief Sets the hook that drops this connector when done.
     * @param callback fired on release; it destroys `this`.
     */
    void set_on_released(std::function<void()> callback)
    {
        m_on_released_extra = std::move(callback);
    }

    /** @brief Returns the underlying fd. */
    [[nodiscard]] const socket::SOCKET& get_fd() const noexcept
    {
        return m_socket.get_fd();
    }

    /** @brief Returns the underlying fd. */
    socket::SOCKET& get_fd() noexcept
    {
        return m_socket.get_fd();
    }

private:
    socket::Socket<Protocol> m_socket;
    OnHandshakeComplete m_on_success;
    std::function<void()> m_on_released_extra;
    telemetry::Telemetry* m_telemetry{nullptr};
};

template<socket::Protocol Protocol>
class WorkerSocket
{
public:
    /**
     * @brief Builds a worker with no callbacks wired.
     * @param socket connected socket this worker reads and writes.
     */
    WorkerSocket(socket::Socket<Protocol> socket, telemetry::Telemetry& telemetry) :
        m_socket{std::move(socket)},
        m_sender{m_socket, telemetry},
        m_receiver{m_socket, telemetry},
        m_telemetry{&telemetry}
    {
    }

    /**
     * @brief Builds a worker with both error callbacks wired.
     * @param socket connected socket this worker reads and writes.
     * @param on_send_error send-failure callback.
     * @param on_receive_error receive-failure callback.
     */
    WorkerSocket(
        socket::Socket<Protocol> socket,
        shared::ErrorCallback on_send_error,
        shared::ErrorCallback on_receive_error,
        telemetry::Telemetry& telemetry
    ) :
        m_socket{std::move(socket)},
        m_sender{m_socket, std::move(on_send_error), telemetry},
        m_receiver{m_socket, std::move(on_receive_error), telemetry},
        m_telemetry{&telemetry}
    {
    }

    /**
     * @brief Builds a fully wired worker and calls `build()`.
     * @param socket connected socket this worker reads and writes.
     * @param on_read read completion callback.
     * @param on_send_error send-failure callback.
     * @param on_receive_error receive-failure callback.
     */
    WorkerSocket(
        socket::Socket<Protocol> socket,
        shared::ReadCallback on_read,
        shared::ErrorCallback on_send_error,
        shared::ErrorCallback on_receive_error,
        telemetry::Telemetry& telemetry
    ) :
        m_socket{std::move(socket)},
        m_sender{m_socket, std::move(on_send_error), telemetry},
        m_receiver{m_socket, std::move(on_read), std::move(on_receive_error), telemetry},
        m_telemetry{&telemetry}
    {
        // Every callback's already wired via the init list — just validate/finalize both halves.
        build();
    }

    /** @brief Closes the socket on the way out. */
    ~WorkerSocket()
    {
        close();
    }

    /** @brief Deleted; live sender and receiver state is bound to one socket. */
    WorkerSocket(const WorkerSocket&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    WorkerSocket& operator=(const WorkerSocket&) = delete;
    /** @brief Deleted; sender and receiver reference `m_socket` by address. */
    WorkerSocket(WorkerSocket&& other) = delete;
    /** @brief Deleted; same internal-reference reasoning as the move ctor. */
    WorkerSocket& operator=(WorkerSocket&& other) = delete;

    /**
     * @brief Sets the read callback.
     * @param on_read new read callback.
     */
    void add_on_read(shared::ReadCallback on_read) &
    {
        m_receiver.add_on_read(std::move(on_read));
    }

    /**
     * @brief Sets the send-error callback.
     * @param on_send_error new send-error callback.
     */
    void add_on_send_error(shared::ErrorCallback on_send_error) &
    {
        m_sender.add_on_error(std::move(on_send_error));
    }

    /**
     * @brief Sets the receive-error callback.
     * @param on_receive_error new receive-error callback.
     */
    void add_on_receive_error(shared::ErrorCallback on_receive_error) &
    {
        m_receiver.add_on_error(std::move(on_receive_error));
    }

    /**
     * @brief Validates and finalizes both sender and receiver.
     * @throws std::runtime_error if either half lacks a callback.
     */
    void build() &
    {
        // Finalize both halves — either can throw if it's missing a required callback.
        m_sender.build();
        m_receiver.build();
    }

    /**
     * @brief Registers sender and receiver against the controller.
     * @tparam Controller handler controller type.
     * @param controller controller to register with.
     */
    template<shared::HandlerController Controller>
    void start(Controller& controller)
    {
        // Register both halves against the controller so they actually get scheduled, and stash
        // the handles so we can release the contracts cleanly during shutdown/drain.
        m_sender_contract.emplace(m_sender.template create<Controller>(controller));
        m_receiver_contract.emplace(m_receiver.template create<Controller>(controller));
    }

    /** @brief Closes both halves, releases their contracts, then the socket. */
    void close()
    {
        // Mark both halves closed before actually tearing down the socket underneath them.
        m_telemetry->debug("io/worker", "fd {} closed", get_fd());
        m_sender.set_closed();
        m_receiver.set_closed();

        // Which contract are we inside right now, if any? A read/send error tears this worker
        // out of the map from inside one of its own callbacks, and that contract's releaser can
        // only run after the callback returns — waiting on it here would just burn the timeout.
        // The *other* contract may still be mid-run on a different thread, and that one must be
        // waited for or `sync_close()` frees the SSL object under its feet.
        const std::uint32_t CURRENT = shared::this_handler::current_id;

        // Release the sender/receiver contracts so the controller stops scheduling them, then
        // wait for the releaser: it runs after any in-flight worker() call returns, which is the
        // only proof this object isn't still being used by another thread.
        if (m_sender_contract.has_value()) {
            const bool IS_CURRENT = m_sender_contract->id() == CURRENT;
            m_sender_contract->release();
            if (!IS_CURRENT) {
                m_sender_contract->wait_release(std::chrono::seconds(2));
            }
            m_sender_contract.reset();
        }
        if (m_receiver_contract.has_value()) {
            const bool IS_CURRENT = m_receiver_contract->id() == CURRENT;
            m_receiver_contract->release();
            if (!IS_CURRENT) {
                m_receiver_contract->wait_release(std::chrono::seconds(2));
            }
            m_receiver_contract.reset();
        }

        m_socket.sync_close();
    }

    /** @brief Returns the sender. */
    [[nodiscard]] const Sender<socket::Socket<Protocol>, socket::SocketStatus>&
    get_sender() const noexcept
    {
        return m_sender;
    }

    /** @brief Returns the sender. */
    Sender<socket::Socket<Protocol>, socket::SocketStatus>& get_sender()
    {
        return m_sender;
    }

    /** @brief Returns the receiver. */
    [[nodiscard]] const Receiver<socket::Socket<Protocol>, socket::SocketStatus>&
    get_receiver() const noexcept
    {
        return m_receiver;
    }

    /** @brief Returns the receiver. */
    Receiver<socket::Socket<Protocol>, socket::SocketStatus>& get_receiver() noexcept
    {
        return m_receiver;
    }

    /** @brief Returns the underlying fd. */
    [[nodiscard]] const socket::SOCKET& get_fd() const noexcept
    {
        return m_socket.get_fd();
    }

    /** @brief Returns the underlying fd. */
    socket::SOCKET& get_fd() noexcept
    {
        return m_socket.get_fd();
    }

private:
    socket::Socket<Protocol> m_socket;
    Sender<socket::Socket<Protocol>, socket::SocketStatus> m_sender;
    Receiver<socket::Socket<Protocol>, socket::SocketStatus> m_receiver;
    std::optional<contract::Contract<>> m_sender_contract;
    std::optional<contract::Contract<>> m_receiver_contract;
    telemetry::Telemetry* m_telemetry{nullptr};
};

// Wrapper that connects the base cocket to the worker and manages the types for the thread model.
template<shared::HandlerController Controller, socket::Protocol Protocol>
class ServerFlowSocket
{
public:
    using ConnectionEstablishedCallback =
        std::move_only_function<shared::ReadCallback(shared::SendCallback, shared::CloseCallback)>;

    /**
     * @brief Wraps a not-yet-listening base socket.
     * @param end endpoint to bind and listen on.
     * @param leverager leverager backing the base socket.
     * @param controller controller workers are registered against.
     */
    ServerFlowSocket(
        socket::Endpoint end,
        Leverager& leverager,
        Controller& controller,
        telemetry::Telemetry& telemetry
    ) :
        m_base_socket{std::move(end), leverager, telemetry},
        m_leverager{leverager},
        m_controller{controller},
        m_on_established{nullptr},
        m_telemetry{&telemetry} {};

    /** @brief Closes the base socket and every live worker. */
    ~ServerFlowSocket()
    {
        // Stop accepting new connections first, then walk and close out every worker still
        // hanging around in the map. Nothing here can actually throw: m_telemetry logging
        // calls are noexcept end to end, and Endpoint::to_string() (the one
        // real throw site this used to guard) is noexcept now too — see its own doc.
        m_base_socket.set_closed();
        // Same releaser race as stop_accepting(): the accept contract's releaser calls back into
        // this object, so it must have run before the members go away.
        if (m_base_socket_contract.has_value()) {
            m_base_socket_contract->release();
            m_base_socket_contract->wait_release(std::chrono::seconds(5));
            m_base_socket_contract.reset();
        }
        m_telemetry->debug(
            "io/flow",
            "closing base socket {}",
            m_base_socket.get_endpoint().to_string()
        );
        for (auto& [fd, worker]: m_workers) {
            worker->close();
        }
        close_pending_connectors();
    }

    /** @brief Deleted; owns live sockets and a worker map. */
    ServerFlowSocket(const ServerFlowSocket&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    ServerFlowSocket& operator=(const ServerFlowSocket&) = delete;

    /**
     * @brief Steals base socket, refs, worker map, and callback.
     * @param other flow socket moved from.
     */
    ServerFlowSocket(ServerFlowSocket&& other) noexcept :
        m_base_socket{std::move(other.m_base_socket)},
        m_leverager{other.m_leverager},
        m_controller{std::move(other.m_controller)},
        m_workers{std::move(other.m_workers)},
        m_pending_connectors{std::move(other.m_pending_connectors)},
        m_on_established(std::move(other.m_on_established)),
        m_base_socket_contract{std::move(other.m_base_socket_contract)},
        m_telemetry{other.m_telemetry}
    {
    }

    /**
     * @brief Move-assign, guarding self-assignment.
     * @param other flow socket moved from.
     * @return `*this`.
     */
    ServerFlowSocket& operator=(ServerFlowSocket&& other) noexcept
    {
        // Guard self-assignment, then steal every bit of `other`'s state.
        if (this != &other) {
            m_base_socket = std::move(other.m_base_socket);
            m_leverager = other.m_leverager;
            m_controller = std::move(other.m_controller);
            m_workers = std::move(other.m_workers);
            m_pending_connectors = std::move(other.m_pending_connectors);
            m_on_established = std::move(other.m_on_established);
            m_base_socket_contract = std::move(other.m_base_socket_contract);
            m_telemetry = other.m_telemetry;
        }
        return *this;
    };

    /**
     * @brief Sets the connection-established callback.
     * @param established callback.
     */
    void add_on_accept(ConnectionEstablishedCallback established) &
    {
        m_on_established = std::move(established);
    }

    /**
     * @brief Overrides the TLS material the base socket loads.
     * @param cert_path PEM certificate chain path.
     * @param key_path PEM private key path.
     */
    void set_certificate(std::string cert_path, std::string key_path) &
    {
        m_base_socket.set_certificate(std::move(cert_path), std::move(key_path));
    }

    /**
     * @brief Validates the callback, wires the accept pipeline, then starts.
     * @throws std::runtime_error if the callback is unset.
     */
    void build() &
    {
        // Established callback's mandatory — nothing to hand new workers off to otherwise.
        if (!m_on_established) {
            throw std::runtime_error(
                "ConnectionEstablished callback must be set before building the ServerFlowSocket"
            );
        }
        // Wire the accept pipeline first, then actually start accepting.
        helper();
        start();
    }

    /** @brief Registers the base socket so it starts accepting. */
    void start()
    {
        m_telemetry->debug(
            "io/flow",
            "base socket {} start",
            m_base_socket.get_endpoint().to_string()
        );
        m_base_socket_contract.emplace(m_base_socket.template create<Controller>(m_controller));
    }

    /** @brief Stops accepting: closes the listener and clears pending handshakes. */
    void stop_accepting()
    {
        m_base_socket.set_closed();
        close_pending_connectors();
        if (m_base_socket_contract.has_value()) {
            m_base_socket_contract->release();
            // The releaser closes the listening socket (SSL_CTX teardown included) through a
            // lambda that captures this object, so it has to finish before we can be destroyed.
            m_base_socket_contract->wait_release(std::chrono::seconds(5));
            m_base_socket_contract.reset();
        }
    }

    /** @brief Stops arming reads on every live worker. */
    void stop_receiving()
    {
        for (auto& [fd, worker]: m_workers) {
            worker->get_receiver().set_closed();
        }
    }

    /** @brief Returns the live worker count. */
    [[nodiscard]] std::size_t active_connections() const noexcept
    {
        return m_workers.size();
    }

    /** @brief Force-closes every live worker. */
    void close_all_workers()
    {
        for (auto& [fd, worker]: m_workers) {
            worker->close();
        }
    }

    /**
     * @brief Waits for every sender queue to empty, then closes each worker.
     * @note No timeout; call after the app stops producing sends.
     */
    void drain_senders() noexcept
    {
        std::vector<std::shared_ptr<WorkerSocket<Protocol>>> workers;
        workers.reserve(m_workers.size());
        for (auto& [fd, worker]: m_workers) {
            workers.push_back(worker);
        }

        while (!workers.empty()) {
            bool all_idle = true;
            for (const auto& worker: workers) {
                if (!worker->get_sender().is_idle()) {
                    all_idle = false;
                    break;
                }
            }
            if (all_idle) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        for (auto& worker: workers) {
            worker->close();
            m_workers.erase(worker->get_fd());
        }
    }

    /**
     * @brief Returns a send callback for the worker owning `fd`.
     * @param fd socket fd to look up.
     * @return callback, or `nullptr` when no worker exists.
     */
    shared::SendCallback on_send(socket::SOCKET socket_fd)
    {
        // Look up the worker for this fd — no worker means no send path.
        auto value = m_workers.find(socket_fd);
        if (value) {
            return [sender = &value->get_sender()](::io::buffering::BufferNode&& node)
            {
                sender->send(std::move(node));
            };
        }
        return nullptr;
    }

private:
    /**
     * @brief Wires accept to handshake, then spawns a worker.
     * @warning Nested lambdas capture raw `this`; outlive in-flight handshakes.
     */
    void helper()
    {
        // Wire what happens on every accepted raw connection.
        m_base_socket.add_on_accept(
            [this](socket::Socket<Protocol> accepted_socket) mutable
            {
                m_telemetry->debug(
                    "io/flow",
                    "accepted {} from {}",
                    m_base_socket.get_endpoint().to_string(),
                    accepted_socket.get_endpoint().to_string()
                );
                // Captured before the move below — accepted_socket is read again afterward (for the
                // "handshake start" log), and reading a moved-from socket's fd would be a genuine
                // use-after-move.
                const auto ACCEPTED_FD = accepted_socket.get_fd();
                // Spin up a connector to drive the TLS handshake to completion for this socket.
                auto connector = std::make_unique<ConnectorSocket<Protocol>>(
                    std::move(accepted_socket),
                    [this](socket::Socket<Protocol> encrypted_socket) mutable
                    {
                        // Handshake landed — build the worker, wiring send/receive error callbacks
                        // that drop the worker out of the map on a fatal I/O error.
                        auto worker = std::make_shared<WorkerSocket<Protocol>>(
                            std::move(encrypted_socket),
                            [this](socket::SOCKET socket_fd, int err)
                            {
                                m_workers.erase(socket_fd);
                                m_telemetry->error(
                                    "io/flow/server",
                                    "send error on socket {}: {} ({})",
                                    socket_fd,
                                    err,
                                    utils::ErrnoTranslator::describe_errno(err)
                                );
                                m_telemetry->event(
                                    "io.flow.server.send_error",
                                    {{"fd", std::to_string(socket_fd)},
                                     {"error_code", std::to_string(err)},
                                     {"error",
                                      std::string{utils::ErrnoTranslator::describe_errno(err)}}}
                                );
                            },
                            [this](socket::SOCKET socket_fd, int err)
                            {
                                m_workers.erase(socket_fd);
                                m_telemetry->error(
                                    "io/flow/server",
                                    "receive error on socket {}: {} ({})",
                                    socket_fd,
                                    err,
                                    utils::ErrnoTranslator::describe_errno(err)
                                );
                                m_telemetry->event(
                                    "io.flow.server.receive_error",
                                    {{"fd", std::to_string(socket_fd)},
                                     {"error_code", std::to_string(err)},
                                     {"error",
                                      std::string{utils::ErrnoTranslator::describe_errno(err)}}}
                                );
                            },
                            *m_telemetry
                        );

                        // Ask the application layer for the actual read handler, handing it a send
                        // callback bound to this worker and a close callback that drops it from the
                        // map.
                        auto read_calback = m_on_established(
                            [worker](::io::buffering::BufferNode&& node)
                            {
                                worker->get_sender().send(std::move(node));
                            },
                            [this, worker]()
                            {
                                m_telemetry->info("io/worker", "fd {} closed", worker->get_fd());
                                worker->close();
                                m_workers.erase(worker->get_fd());
                            }
                        );

                        // Wire the read callback, finalize the worker, then register it against the
                        // controller so it actually gets scheduled.
                        worker->add_on_read(std::move(read_calback));
                        worker->build();

                        worker->template start<Controller>(m_controller);

                        m_telemetry->debug(
                            "io/flow",
                            "fd {} connected under {}",
                            worker->get_fd(),
                            m_base_socket.get_endpoint().to_string()
                        );

                        // Stash it so on_send()/the destructor can find it later.
                        m_workers.insert(worker->get_fd(), std::move(worker));
                    },
                    *m_telemetry
                );

                // m_pending_connectors owns the connector outright for as long as its handshake
                // stays in flight — see close_pending_connectors() and the member's own doc.
                // set_on_released() erases this entry (destroying the connector, which closes its
                // socket via ~ConnectorSocket()/~Socket()) the instant the handshake actually
                // finishes, success or failure alike.
                connector->set_on_released(
                    [this, ACCEPTED_FD]()
                    {
                        m_pending_connectors.erase(ACCEPTED_FD);
                    }
                );

                // Register the connector against the controller, then hand ownership to
                // m_pending_connectors so it stays alive across the multi-step handshake.
                m_telemetry->debug("io/flow", "fd {} handshake start", ACCEPTED_FD);
                connector->template create<Controller>(m_controller);
                m_pending_connectors.insert(ACCEPTED_FD, std::move(connector));
            }
        );

        // Accept callback's wired — finalize the base socket itself.
        m_telemetry->debug(
            "io/flow",
            "base socket {} start",
            m_base_socket.get_endpoint().to_string()
        );
        m_base_socket.build();
    }

    /**
     * @brief Clears connectors still mid-handshake, closing their sockets.
     * @note Plain `clear()`; each destructor closes its own socket.
     */
    void close_pending_connectors()
    {
        m_pending_connectors.clear();
    }

    ServerBaseSocket<Protocol> m_base_socket;
    std::reference_wrapper<Leverager> m_leverager;
    std::reference_wrapper<Controller> m_controller;
    hashmap::swiss::SwissHashMap<socket::SOCKET, std::shared_ptr<WorkerSocket<Protocol>>> m_workers;
    hashmap::swiss::SwissHashMap<socket::SOCKET, std::unique_ptr<ConnectorSocket<Protocol>>>
        m_pending_connectors;
    ConnectionEstablishedCallback m_on_established;
    std::optional<contract::Contract<>> m_base_socket_contract;
    telemetry::Telemetry* m_telemetry{nullptr};
};

template<shared::HandlerController Controller, socket::Protocol Protocol>
class ClientFlowSocket
{
public:
    using ConnectionEstablishedCallback =
        std::move_only_function<shared::ReadCallback(shared::SendCallback, shared::CloseCallback)>;

    /**
     * @brief Wraps a client flow socket; connect comes later.
     * @param end endpoint to connect to.
     * @param leverager leverager backing the connection.
     * @param controller controller the connector registers with.
     * @param verify_peer forwarded to `Socket::set_verify_peer()`.
     */
    ClientFlowSocket(
        socket::Endpoint end,
        Leverager& leverager,
        Controller& controller,
        telemetry::Telemetry& telemetry,
        bool verify_peer = true
    ) :
        m_endpoint{std::move(end)},
        m_leverager{leverager},
        m_controller{controller},
        m_on_established{nullptr},
        m_verify_peer{verify_peer},
        m_telemetry{&telemetry}
    {
    }

    /** @brief Closes out the live worker, if any. */
    ~ClientFlowSocket()
    {
        // m_worker is a single optional, not a range — close it directly if it's there.
        if (m_worker) {
            (*m_worker)->close();
        }
    }

    /** @brief Deleted; owns a live socket and worker. */
    ClientFlowSocket(const ClientFlowSocket&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    ClientFlowSocket& operator=(const ClientFlowSocket&) = delete;

    /**
     * @brief Steals endpoint, refs, worker, and callback.
     * @param other flow socket moved from.
     */
    ClientFlowSocket(ClientFlowSocket&& other) noexcept :
        m_endpoint{std::move(other.m_endpoint)},
        m_leverager{other.m_leverager},
        m_controller{std::move(other.m_controller)},
        m_worker{std::move(other.m_worker)},
        m_pending_connector{std::move(other.m_pending_connector)},
        m_on_established{std::move(other.m_on_established)},
        m_verify_peer{other.m_verify_peer},
        m_telemetry{other.m_telemetry}
    {
    }

    /**
     * @brief Move-assign, guarding self-assignment.
     * @param other flow socket moved from.
     * @return `*this`.
     */
    ClientFlowSocket& operator=(ClientFlowSocket&& other) noexcept
    {
        // Guard self-assignment, then steal every bit of `other`'s state.
        if (this != &other) {
            m_endpoint = std::move(other.m_endpoint);
            m_leverager = other.m_leverager;
            m_controller = std::move(other.m_controller);
            m_worker = std::move(other.m_worker);
            m_pending_connector = std::move(other.m_pending_connector);
            m_on_established = std::move(other.m_on_established);
            m_verify_peer = other.m_verify_peer;
            m_telemetry = other.m_telemetry;
        }
        return *this;
    }

    /**
     * @brief Sets the connection-established callback.
     * @param established callback.
     */
    void add_on_accept(ConnectionEstablishedCallback established) &
    {
        m_on_established = std::move(established);
    }

    /**
     * @brief Validates the callback, then runs the connect sequence.
     * @return success, or an error string.
     */
    std::expected<void, std::string> build() &
    {
        // Established callback's mandatory before the connect/handshake sequence can hand
        // anything off.
        if (!m_on_established) {
            return std::unexpected(
                "ConnectionEstablished callback must be set before building the ClientFlowSocket"
            );
        }
        // Callback confirmed — drive the actual connect/handshake/worker-setup sequence.
        return helper();
    }

    /**
     * @brief Returns a send callback for the live worker.
     * @return callback, or `nullptr` before a worker exists.
     */
    shared::SendCallback on_send()
    {
        // Check has_value() first, only then dereference — an empty m_worker just falls
        // through to nullptr instead of throwing std::bad_optional_access.
        if (m_worker.has_value()) {
            auto& value = *m_worker;
            return [sender = &value->get_sender()](::io::buffering::BufferNode&& node)
            {
                sender->send(std::move(node));
            };
        }
        return nullptr;
    }

    /**
     * @brief Reports whether a worker or connector is alive.
     * @return true when something is in flight.
     */
    [[nodiscard]] bool is_running() const noexcept
    {
        return m_worker.has_value() || m_pending_connector.has_value();
    }

    /**
     * @brief Retries connect, deferring while a handshake is in flight.
     * @return success, or an error string.
     */
    std::expected<void, std::string> retry()
    {
        if (m_worker.has_value()) {
            return std::unexpected("client worker already connected and running");
        }
        if (m_pending_connector.has_value()) {
            m_retry = true;
            return {};
        }
        return helper();
    }

private:
    /**
     * @brief Connects a raw socket and flips it non-blocking.
     * @param endpoint target endpoint.
     * @param verify_peer forwarded to `Socket::set_verify_peer()`.
     * @return connected socket, or an error message.
     */
    static std::expected<socket::Socket<Protocol>, std::string>
    create_socket(
        socket::Endpoint endpoint,
        bool verify_peer,
        telemetry::Telemetry& telemetry
    )
    {
        // Build the raw socket and advertise h2 before doing anything else.
        socket::Socket<Protocol> socket{std::move(endpoint), telemetry, std::nullopt};
        socket.add_alpn_proto("h2");
        socket.set_verify_peer(verify_peer);

        // Attempt the sync connect — helper() checks the result below instead of assuming
        // success.
        auto connect_status = socket.sync_connect();
        if (connect_status.get_status() != socket::VALUES::VALID) {
            return std::unexpected(
                std::format("connect to {} failed", socket.get_endpoint().to_string())
            );
        }
        // Connected — flip non-blocking and hand the socket back.
        socket.set_non_blocking();
        return socket;
    }

    /**
     * @brief Drives connect, handshake, then worker setup.
     * @warning Nested lambdas capture raw `this`; outlive in-flight handshakes.
     * @return success, or an error string.
     */
    std::expected<void, std::string> helper()
    {
        // Build and connect the raw socket first.
        m_telemetry->debug("io/flow", "base socket {} start", m_endpoint.to_string());

        auto socket_result = create_socket(m_endpoint, m_verify_peer, *m_telemetry);
        if (!socket_result) {
            return std::unexpected(socket_result.error());
        }
        auto socket = std::move(*socket_result);

        m_telemetry->debug("io/flow", "fd {} handshake start", socket.get_fd());

        // Spin up a connector to drive the TLS handshake for this socket.
        auto connector = std::make_unique<ConnectorSocket<Protocol>>(
            std::move(socket),
            [this](socket::Socket<Protocol> encrypted_socket) mutable
            {
                // Handshake landed — build the worker, wiring send/receive error callbacks that
                // drop this client's worker on a fatal I/O error.
                auto worker = std::make_shared<WorkerSocket<Protocol>>(
                    std::move(encrypted_socket),
                    [this](socket::SOCKET socket_fd, int err)
                    {
                        m_worker.reset();
                        m_telemetry->error(
                            "io/flow/server",
                            "send error on socket {}: {} ({})",
                            socket_fd,
                            err,
                            utils::ErrnoTranslator::describe_errno(err)
                        );
                        m_telemetry->event(
                            "io.flow.server.send_error",
                            {{"fd", std::to_string(socket_fd)},
                             {"error_code", std::to_string(err)},
                             {"error", std::string{utils::ErrnoTranslator::describe_errno(err)}}}
                        );
                    },
                    [this](socket::SOCKET socket_fd, int err)
                    {
                        m_worker.reset();
                        m_telemetry->error(
                            "io/flow/server",
                            "receive error on socket {}: {} ({})",
                            socket_fd,
                            err,
                            utils::ErrnoTranslator::describe_errno(err)
                        );
                        m_telemetry->event(
                            "io.flow.server.receive_error",
                            {{"fd", std::to_string(socket_fd)},
                             {"error_code", std::to_string(err)},
                             {"error", std::string{utils::ErrnoTranslator::describe_errno(err)}}}
                        );
                    },
                    *m_telemetry
                );

                // Ask the application layer for the read handler, handing it a send callback
                // bound to this worker and a close callback that resets m_worker.
                auto read_calback = m_on_established(
                    [worker](::io::buffering::BufferNode&& node)
                    {
                        worker->get_sender().send(std::move(node));
                    },
                    [this, worker]()
                    {
                        m_telemetry->info("io/worker", "fd {} closed", worker->get_fd());
                        worker->close();
                        m_worker.reset();
                    }
                );

                // Wire the read callback, finalize the worker, then register it against the
                // controller so it actually gets scheduled.
                worker->add_on_read(std::move(read_calback));
                worker->build();

                worker->template start<Controller>(m_controller);

                m_telemetry->debug(
                    "io/flow",
                    "fd {} connected under {}",
                    worker->get_fd(),
                    m_endpoint.to_string()
                );

                // Stash it so on_send()/the destructor can find it later.
                m_worker.emplace(std::move(worker));
            },
            *m_telemetry
        );

        connector->set_on_released(
            [this]()
            {
                m_pending_connector.reset();
                if (m_retry && !m_worker.has_value()) {
                    m_retry = false;
                    auto result = helper();
                    if (!result) {
                        m_telemetry->warning("io/flow", "retry connect failed: {}", result.error());
                    }
                }
            }
        );

        // Register the connector against the controller, then hand ownership to
        // m_pending_connector so it stays alive across the multi-step handshake.
        connector->template create<Controller>(m_controller);
        m_pending_connector.emplace(std::move(connector));
        return {};
    }

    socket::Endpoint m_endpoint;
    std::reference_wrapper<Leverager> m_leverager;
    std::reference_wrapper<Controller> m_controller;
    std::optional<std::shared_ptr<WorkerSocket<Protocol>>> m_worker;
    std::optional<std::unique_ptr<ConnectorSocket<Protocol>>> m_pending_connector;
    ConnectionEstablishedCallback m_on_established;
    bool m_verify_peer;
    bool m_retry{false};
    telemetry::Telemetry* m_telemetry{nullptr};
};

} // namespace io::base::flow::sync
