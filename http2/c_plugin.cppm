module;

#include <congelado/cpp_plugin.hpp>

export module http2_protocol_plugin_c;

import std;
import shared;
import interfaces;
import core_router;
import core_contract;
import core_config;
import core_events;
import core_logger;
import io_base_engine;
import io_base_leverage;
import io_layer_http2;

namespace {

class Http2CPlugin final : public plugin::CppPlugin
{
public:
    static std::string_view plugin_name()
    {
        return "http2";
    }

    static std::string_view plugin_version()
    {
        return "1.0.0";
    }

    static std::uint32_t plugin_capabilities()
    {
        return 2;
    }

    std::string_view name() const override
    {
        return plugin_name();
    }

    std::string_view version() const override
    {
        return plugin_version();
    }

    void configure(const CongeladoConfig* config) override
    {
        if (config == nullptr) {
            return;
        }
        for (std::size_t i = 0; i + 1 < config->count; i += 2) {
            const std::string key{config->entries[i].data, config->entries[i].size};
            const std::string value{
                config->entries[i + 1].data,
                config->entries[i + 1].size,
            };
            if (key == "host") {
                m_host = value;
            } else if (key == "cert") {
                m_cert = value;
            } else if (key == "key") {
                m_key = value;
            } else if (key == "port") {
                std::from_chars(value.data(), value.data() + value.size(), m_port);
            }
        }
    }

    std::int32_t on_ready() override
    {
        auto* router = static_cast<core::router::RouterContext<>*>(
            service(CONGELADO_SERVICE_ROUTER_CONTEXT)
        );
        auto* group = static_cast<core::contract::ContractGroup<>*>(
            service(CONGELADO_SERVICE_CONTRACT_GROUP)
        );
        auto* leverager =
            static_cast<io::base::leverage::Leverager<io::base::leverage::Context>*>(
                service(CONGELADO_SERVICE_LEVERAGER)
            );
        if (router == nullptr || group == nullptr || leverager == nullptr || m_host.empty() ||
            m_port == 0) {
            return -1;
        }

        try {
            m_server = std::make_unique<io::layer::http2::Server>();
            m_server->build(static_cast<void*>(router));

            // The router executor is a contract worker owned by the host: without this the
            // dispatch closure queues a request and only *then* discovers it has no way to wake
            // anything, so every parsed request silently sits in the executor's pending queue.
            m_executor_contract.emplace(
                m_server->executor()
                    .template create<core::contract::ContractGroup<>>(*group)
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
                io::base::socket::Endpoint{m_host, m_port},
                *leverager,
                *group
            );
            if (!m_cert.empty() && !m_key.empty()) {
                m_flow->set_certificate(m_cert, m_key);
            }
            m_flow->add_on_accept(
                [this](shared::SendCallback send, shared::CloseCallback close)
                    -> shared::ReadCallback
                {
                    return m_server->on_connect(std::move(send), std::move(close));
                }
            );
            m_flow->build();
            return 0;
        } catch (...) {
            return -1;
        }
    }

    void on_shutdown() override
    {
        if (m_flow) {
            m_flow->stop_accepting();
        }
        if (m_server) {
            m_server->close();
        }
        m_flow.reset();
        // Executor lives inside the server, so drop its contract first.
        m_executor_contract.reset();
        m_server.reset();
    }

private:
    [[nodiscard]] void* service(std::uint32_t id) const
    {
        const auto* host = this->host();
        if (host == nullptr) {
            return nullptr;
        }
        CongeladoValue out{};
        if (host->service_call(host->ctx, id, 0, nullptr, 0, &out) != 0 ||
            out.tag != CONGELADO_VALUE_HANDLE) {
            return nullptr;
        }
        return out.ptr;
    }

    std::string m_host;
    std::string m_cert;
    std::string m_key;
    std::uint16_t m_port{0};
    std::unique_ptr<io::layer::http2::Server> m_server;
    std::optional<core::contract::Contract<>> m_executor_contract;
    std::optional<io::base::flow::sync::ServerFlowSocket<
        core::contract::ContractGroup<>,
        io::base::socket::Protocol::TLS>>
        m_flow;
};

} // namespace

CONGELADO_CPP_PLUGIN(Http2CPlugin)
