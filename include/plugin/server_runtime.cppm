module;

#include <congelado/c_plugin.h>
#include <csignal>

export module plugin_server_runtime;

import std;
import interfaces;
import core_config;
import core_events;
import core_logger;
import core_otel;
import core_router;
import core_contract;
import core_serde;
import io_base_leverage;
import plugin_host_services;
import plugin_runtime;

export namespace plugin {

class ServerRuntimeOptions
{
    public:
    std::filesystem::path config_path{"deploy/config/congelado.toml"};
    std::filesystem::path plugin_directory{"plugins"};
    bool recursive_plugins{false};
    std::size_t threads{0};
};

/** @brief Host runtime: owns core contexts, loads plugins, and drives their lifecycle. */
class ServerRuntime
{
public:
    explicit ServerRuntime(ServerRuntimeOptions options = {}) :
        m_options{std::move(options)},
        m_config{load_config(m_options.config_path)},
        m_router{},
        m_host{},
        m_plugins{std::make_unique<PluginRuntime>(m_host, m_config)}
    {
        const std::size_t THREADS =
            m_options.threads != 0
                ? m_options.threads
                : m_config.get_threads().value_or(std::thread::hardware_concurrency());
        m_thread_pool.emplace(m_contract_group, THREADS);

        core::logger::LoggerRegistry::set_active(&m_logger_registry);
        serde::SerdeFormatRegistry::set_active(&m_serde_registry);
        core::otel::TracerRegistry::set_active(&m_tracer_registry);
        core::otel::MeterRegistry::set_active(&m_meter_registry);
        core::otel::LogRecordRegistry::set_active(&m_log_record_registry);

        m_host.set_log(
            [](std::int32_t level, std::string_view message)
            {
                switch (level) {
                    case 0:
                        core::logger::debug("plugin", "{}", message);
                        break;
                    case 1:
                        core::logger::info("plugin", "{}", message);
                        break;
                    case 2:
                        core::logger::warning("plugin", "{}", message);
                        break;
                    default:
                        core::logger::error("plugin", "{}", message);
                        break;
                }
            }
        );

        m_host.bind_handle(CONGELADO_SERVICE_ROUTER_CONTEXT, &m_router);
        m_host.bind_handle(CONGELADO_SERVICE_CONTRACT_GROUP, &m_contract_group);
        m_host.bind_handle(CONGELADO_SERVICE_CONTRACT_REGISTRY, &m_contract_registry);
        m_host.bind_handle(CONGELADO_SERVICE_LEVERAGER, &m_leverager);
        m_host.bind_handle(CONGELADO_SERVICE_CONFIG, &m_config);

        install_health_route();
    }

    ServerRuntime(const ServerRuntime&) = delete;
    ServerRuntime& operator=(const ServerRuntime&) = delete;

    ~ServerRuntime()
    {
        stop();
    }

    int run()
    {
        const std::size_t LOADED = m_plugins->load_directory(
            m_options.plugin_directory,
            m_options.recursive_plugins
        );
        core::logger::important(
            "server",
            "loaded {} plugin(s) from '{}'",
            LOADED,
            m_options.plugin_directory.string()
        );
        if (!m_plugins->start()) {
            core::logger::error("server", "plugin startup failed");
            return 1;
        }

        install_signal_handlers();
        core::logger::important("server", "runtime ready");
        while (!g_shutdown_requested.load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(std::chrono::milliseconds{100});
        }

        core::logger::important("server", "shutdown requested");
        stop();
        return 0;
    }

    void stop() noexcept
    {
        if (m_stopped) {
            return;
        }
        m_stopped = true;
        m_plugins->shutdown();
        m_thread_pool.reset();
        m_log_record_registry.clear();
        core::logger::LoggerRegistry::set_active(nullptr);
        serde::SerdeFormatRegistry::set_active(nullptr);
        core::otel::TracerRegistry::set_active(nullptr);
        core::otel::MeterRegistry::set_active(nullptr);
        core::otel::LogRecordRegistry::set_active(nullptr);
    }

    void request_shutdown() noexcept
    {
        g_shutdown_requested.store(true, std::memory_order_relaxed);
    }

    [[nodiscard]] core::router::RouterContext<>& router() noexcept
    {
        return m_router;
    }

    [[nodiscard]] plugin::PluginRuntime& plugins() noexcept
    {
        return *m_plugins;
    }

private:
    static std::atomic<bool> g_shutdown_requested;

    static void handle_signal(int) noexcept
    {
        g_shutdown_requested.store(true, std::memory_order_relaxed);
    }

    static void install_signal_handlers() noexcept
    {
        std::signal(SIGINT, handle_signal);
        std::signal(SIGTERM, handle_signal);
#ifdef SIGPIPE
        // A client that hangs up mid-write must not take the whole server down. Everything here
        // writes to sockets from contract worker threads, where SIGPIPE defaults to a fatal
        // signal — without this, one disconnecting peer kills the process (exit 141).
        std::signal(SIGPIPE, SIG_IGN);
#endif
    }

    static core::config::Config load_config(const std::filesystem::path& path)
    {
        std::error_code error;
        if (path.empty() || !std::filesystem::exists(path, error)) {
            core::logger::warning("server", "config '{}' not found; using defaults", path.string());
            return {};
        }
        auto loaded = core::config::load(path);
        if (!loaded) {
            core::logger::error("server", "config error: {}", loaded.error());
            return {};
        }
        core::logger::important("server", "loaded config '{}'", path.string());
        return std::move(*loaded);
    }

    void install_health_route()
    {
        const auto HANDLER = [](interfaces::io::IRequest&, interfaces::io::IResponse& res, std::function<void()> send)
        {
            constexpr std::string_view BODY = R"({"status":"ok"})";
            std::vector<std::byte> body;
            body.reserve(BODY.size());
            for (const char character: BODY) {
                body.push_back(static_cast<std::byte>(character));
            }
            res.set_status(interfaces::io::types::Status::OK);
            res.add_header(interfaces::io::types::Token::CONTENT_TYPE, "application/json");
            res.set_body(std::move(body));
            send();
        };
        std::move(core::router::Router<>{m_router, "health"}).get(HANDLER);
    }

    ServerRuntimeOptions m_options;
    core::config::Config m_config;
    core::router::RouterContext<> m_router;
    core::logger::LoggerRegistry m_logger_registry;
    serde::SerdeFormatRegistry m_serde_registry;
    core::otel::TracerRegistry m_tracer_registry;
    core::otel::MeterRegistry m_meter_registry;
    core::otel::LogRecordRegistry m_log_record_registry;
    core::contract::ContractRegistry m_contract_registry;
    core::contract::ContractGroup<> m_contract_group;
    io::base::leverage::Leverager<io::base::leverage::Context> m_leverager;
    std::optional<core::contract::ContractThreadPool<>> m_thread_pool;
    plugin::HostServices m_host;
    std::unique_ptr<plugin::PluginRuntime> m_plugins;
    bool m_stopped{false};
};

std::atomic<bool> ServerRuntime::g_shutdown_requested{false};

} // namespace plugin
