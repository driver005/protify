module;

#include <csignal>
#include <cstdio>

export module protify:server;

import std;
import shared;
import interfaces;
import contract;
import telemetry;
import io_base_engine;
import io_base_leverage;
import io_layer_http2;
import :types;
import :route_builder;

export namespace protify {

/**
 * @brief Standalone HTTP/2 server for SDK users.
 * @note Owns the route context, contract pool, leverager, and TLS accept flow.
 * @note Register routes, then call `listen()` (blocking) or `start()`/`stop()`.
 */
class Server
{
public:
    explicit Server(ServerOptions options = {}) :
        m_options{std::move(options)},
        m_routes{m_telemetry},
        m_group{m_telemetry}
    {
    }

    ~Server()
    {
        stop();
    }

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;
    Server(Server&&) = delete;
    Server& operator=(Server&&) = delete;

    /**
     * @brief The route builder, for direct access.
     * @return the route builder.
     */
    [[nodiscard]] RouteBuilder& routes() noexcept
    {
        return m_routes;
    }

    /**
     * @brief Appends a global middleware.
     * @param middleware the middleware to append.
     * @return `*this`, for chaining.
     */
    Server& use(interfaces::MiddlewareFn middleware)
    {
        m_routes.use(middleware);
        return *this;
    }

    Server& get(std::string_view path, RouteBuilder::Handler handler)
    {
        m_routes.get(path, std::move(handler));
        return *this;
    }

    Server& post(std::string_view path, RouteBuilder::Handler handler)
    {
        m_routes.post(path, std::move(handler));
        return *this;
    }

    Server& put(std::string_view path, RouteBuilder::Handler handler)
    {
        m_routes.put(path, std::move(handler));
        return *this;
    }

    Server& patch(std::string_view path, RouteBuilder::Handler handler)
    {
        m_routes.patch(path, std::move(handler));
        return *this;
    }

    Server& del(std::string_view path, RouteBuilder::Handler handler)
    {
        m_routes.del(path, std::move(handler));
        return *this;
    }

    Server& head(std::string_view path, RouteBuilder::Handler handler)
    {
        m_routes.head(path, std::move(handler));
        return *this;
    }

    Server& options(std::string_view path, RouteBuilder::Handler handler)
    {
        m_routes.options(path, std::move(handler));
        return *this;
    }

    /**
     * @brief Builds routes, starts workers, binds the listener, and accepts connections.
     * @note Non-blocking and one-shot: the route context is consumed on the first call.
     * @return success, or an error describing the first failure.
     */
    std::expected<void, std::string> start()
    {
        if (m_started) {
            return std::unexpected("server already started");
        }
        if (m_consumed) {
            return std::unexpected("server route table already consumed; create a new Server");
        }
        m_consumed = true;

        try {
            const std::size_t THREADS =
                m_options.threads != 0
                    ? m_options.threads
                    : std::max<std::size_t>(1, std::thread::hardware_concurrency());
            m_pool.emplace(m_group, THREADS, m_telemetry);

            auto handler = m_routes.build();
            m_server = std::make_unique<io::layer::http2::Server>(m_telemetry);
            m_server->build(std::move(handler));

            m_executor_contract.emplace(
                m_server->executor().create<contract::ContractGroup<>>(m_group)
            );
            m_server->executor().set_wake(
                [this]
                {
                    if (m_executor_contract) {
                        m_executor_contract->schedule();
                    }
                }
            );

            m_flow.emplace(
                io::base::socket::Endpoint{m_options.address, m_options.port},
                m_leverager,
                m_group,
                m_telemetry
            );

            if (!m_options.cert.empty() || !m_options.key.empty()) {
                if (m_options.cert.empty() || m_options.key.empty()) {
                    stop();
                    return std::unexpected("cert and key must both be set");
                }
                m_flow->set_certificate(m_options.cert, m_options.key);
            }

            m_flow->add_on_accept(
                [this](shared::SendCallback send, shared::CloseCallback close)
                    -> shared::ReadCallback
                {
                    return m_server->on_connect(std::move(send), std::move(close));
                }
            );
            m_flow->build();

            m_started = true;
            return {};
        } catch (const std::exception& exception) {
            stop();
            return std::unexpected(exception.what());
        } catch (...) {
            stop();
            return std::unexpected("unknown server startup failure");
        }
    }

    /**
     * @brief Starts the server and blocks until SIGINT or SIGTERM, then shuts down.
     * @return process exit code: 0 on clean shutdown, 1 if startup failed.
     */
    int listen()
    {
        shutdown_flag().store(false, std::memory_order_relaxed);
        install_signal_handlers();

        auto started = start();
        if (!started) {
            std::println(stderr, "protify: server failed to start: {}", started.error());
            return 1;
        }

        while (!shutdown_flag().load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(std::chrono::milliseconds{100});
        }

        stop();
        return 0;
    }

    /** @brief Stops accepting connections, sends GOAWAY on live sessions, and drains. */
    void stop() noexcept
    {
        try {
            if (m_flow) {
                m_flow->stop_accepting();
            }
            if (m_server) {
                m_server->close();
            }
            m_flow.reset();
            m_executor_contract.reset();
            m_server.reset();
        } catch (...) { // NOLINT(bugprone-empty-catch) — shutdown must never throw.
        }
        m_started = false;
    }

    /**
     * @brief Whether the server is currently accepting connections.
     * @return true after a successful `start()` and before `stop()`.
     */
    [[nodiscard]] bool running() const noexcept
    {
        return m_started;
    }

private:
    /** @brief The process-wide shutdown flag shared by the signal handlers. */
    static std::atomic<bool>& shutdown_flag() noexcept
    {
        static std::atomic<bool> flag{false};
        return flag;
    }

    /** @brief Signal handler that flips the shutdown flag. */
    static void handle_signal(int) noexcept
    {
        shutdown_flag().store(true, std::memory_order_relaxed);
    }

    /** @brief Installs SIGINT/SIGTERM handlers and ignores SIGPIPE. */
    static void install_signal_handlers() noexcept
    {
        std::signal(SIGINT, handle_signal);
        std::signal(SIGTERM, handle_signal);
#ifdef SIGPIPE
        // A peer hanging up mid-write must not kill the process from a worker thread.
        std::signal(SIGPIPE, SIG_IGN);
#endif
    }

    ServerOptions m_options;
    telemetry::Telemetry m_telemetry;
    RouteBuilder m_routes;
    contract::ContractGroup<> m_group;
    std::optional<contract::ContractThreadPool<>> m_pool;
    io::base::leverage::Leverager<io::base::leverage::Context> m_leverager;
    std::unique_ptr<io::layer::http2::Server> m_server;
    std::optional<io::base::flow::sync::
                      ServerFlowSocket<contract::ContractGroup<>, io::base::socket::Protocol::TLS>>
        m_flow;
    std::optional<contract::Contract<>> m_executor_contract;
    bool m_started{false};
    bool m_consumed{false};
};

} // namespace protify
