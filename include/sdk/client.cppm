export module protify:client;

import std;
import interfaces;
import contract;
import telemetry;
import io_base_engine;
import io_base_leverage;
import io_buffering;
import io_layer_http2;
import :types;

export namespace protify {

/**
 * @brief HTTP/2 client for SDK users.
 * @note Construction connects and waits for the TLS handshake; failure throws.
 * @note `request()` callbacks run exactly once, on a contract worker thread.
 */
class Client
{
public:
    explicit Client(ClientOptions options = {}) :
        m_options{std::move(options)},
        m_group{m_telemetry}
    {
        const std::size_t THREADS = std::max<std::size_t>(1, std::thread::hardware_concurrency());
        m_pool.emplace(m_group, THREADS, m_telemetry);

        m_http = std::make_unique<io::layer::http2::Client>(
            [this](
                interfaces::io::IRequest& request,
                interfaces::io::IResponse& response,
                std::function<void()>
            )
            {
                on_response(request, response);
            },
            m_telemetry
        );

        auto connected = m_http->connect(
            io::base::socket::Endpoint{m_options.address, m_options.port},
            m_leverager,
            m_group,
            m_options.verify_peer,
            [this]
            {
                mark_connected();
            }
        );
        if (!connected) {
            throw std::runtime_error(connected.error());
        }

        bool timed_out = false;
        {
            std::unique_lock lock{m_mutex};
            timed_out = !m_connect_cv.wait_for(
                lock,
                m_options.connect_timeout,
                [this]
                {
                    return m_connected;
                }
            );
        }
        if (timed_out) {
            // Tear the flow down before unwinding so the handshake callback cannot touch
            // members that are about to be destroyed.
            m_http.reset();
            m_pool.reset();
            throw std::runtime_error(
                std::format("connect to {}:{} timed out", m_options.address, m_options.port)
            );
        }
    }

    ~Client()
    {
        close();
        // Join the workers before the mutex/maps are destroyed. Do not destroy a Client from
        // inside one of its own callbacks: this join would target the calling thread.
        m_pool.reset();
    }

    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;
    Client(Client&&) = delete;
    Client& operator=(Client&&) = delete;

    /**
     * @brief Sends an HTTP request; the callback runs once when the response arrives.
     * @param method the HTTP method.
     * @param path the request path, query string included.
     * @param body the request body; empty for no body.
     * @param headers extra request headers.
     * @param callback the response callback; may be empty to fire and forget.
     * @note Fires the callback on the calling thread if the response already arrived.
     * @return success once the request was framed and sent, or an error.
     */
    std::expected<void, std::string> request(
        Method method,
        std::string_view path,
        std::string_view body,
        std::vector<Header> headers,
        ResponseCallback callback
    )
    {
        bool completed_early = false;
        ResponseData early{};
        {
            // Hold the lock across framing/sending so close() cannot destroy the HTTP/2 client
            // out from under this call, and so the pending registration always lands before
            // the response dispatch can look it up.
            std::lock_guard lock{m_mutex};
            if (!m_http) {
                return std::unexpected("client is not connected");
            }
            if (m_closed) {
                return std::unexpected("client is closed");
            }

            auto request = m_http->create_request(0);
            if (!request) {
                return std::unexpected("failed to create request");
            }

            request->add_method(method);
            request->add_path(path);
            request->add_scheme("https");
            request->add_authority(std::format("{}:{}", m_options.address, m_options.port));
            for (const auto& [name, value]: headers) {
                request->add_header(name, value);
            }
            if (!body.empty()) {
                request->add_header(Token::CONTENT_LENGTH, std::to_string(body.size()));
                std::vector<std::byte> bytes;
                bytes.reserve(body.size());
                for (const char character: body) {
                    bytes.push_back(static_cast<std::byte>(character));
                }
                request->set_body(std::move(bytes));
            }

            std::uint32_t stream_id = 0;
            try {
                stream_id = m_http->send(*request);
            } catch (const std::exception& exception) {
                return std::unexpected(exception.what());
            } catch (...) {
                return std::unexpected("unknown send failure");
            }
            if (stream_id == 0) {
                return std::unexpected("request was not sent");
            }

            auto completed = m_completed.find(stream_id);
            if (completed != m_completed.end()) {
                early = std::move(completed->second);
                m_completed.erase(completed);
                completed_early = true;
            } else {
                // Register even an empty callback so the dispatch path consumes and drops the
                // response instead of parking it in the completed map forever.
                m_pending.emplace(stream_id, std::move(callback));
            }
        }

        if (completed_early && callback) {
            callback(std::move(early));
        }
        return {};
    }

    std::expected<void, std::string> get(std::string_view path, ResponseCallback callback)
    {
        return request(Method::GET, path, {}, {}, std::move(callback));
    }

    std::expected<void, std::string>
    post(std::string_view path, std::string_view body, ResponseCallback callback)
    {
        return request(Method::POST, path, body, {}, std::move(callback));
    }

    std::expected<void, std::string>
    put(std::string_view path, std::string_view body, ResponseCallback callback)
    {
        return request(Method::PUT, path, body, {}, std::move(callback));
    }

    std::expected<void, std::string>
    patch(std::string_view path, std::string_view body, ResponseCallback callback)
    {
        return request(Method::PATCH, path, body, {}, std::move(callback));
    }

    std::expected<void, std::string> del(std::string_view path, ResponseCallback callback)
    {
        return request(Method::DELETE, path, {}, {}, std::move(callback));
    }

    std::expected<void, std::string> head(std::string_view path, ResponseCallback callback)
    {
        return request(Method::HEAD, path, {}, {}, std::move(callback));
    }

    /** @brief Tears down the connection and fails every pending callback with `client closed`. */
    void close() noexcept
    {
        std::unique_ptr<io::layer::http2::Client> client;
        std::unordered_map<std::uint32_t, ResponseCallback> pending;
        {
            std::lock_guard lock{m_mutex};
            if (m_closed) {
                return;
            }
            m_closed = true;
            client = std::move(m_http);
            pending = std::move(m_pending);
            m_completed.clear();
        }
        client.reset();
        for (auto& [stream_id, callback]: pending) {
            if (callback) {
                callback(std::unexpected("client closed"));
            }
        }
    }

    /**
     * @brief Whether the connection is up.
     * @return true once the TLS handshake completed and close() has not run.
     */
    [[nodiscard]] bool connected() const noexcept
    {
        std::lock_guard lock{m_mutex};
        return m_connected && !m_closed;
    }

private:
    /** @brief Marks the connection up and wakes the constructor's wait. */
    void mark_connected() noexcept
    {
        {
            std::lock_guard lock{m_mutex};
            m_connected = true;
        }
        m_connect_cv.notify_all();
    }

    /** @brief Copies a response and hands it to the matching pending callback. */
    void on_response(interfaces::io::IRequest&, interfaces::io::IResponse& response)
    {
        ResponseData data = copy_response(response);
        ResponseCallback callback;
        {
            std::lock_guard lock{m_mutex};
            if (m_closed) {
                return;
            }
            auto pending = m_pending.find(data.stream_id);
            if (pending != m_pending.end()) {
                callback = std::move(pending->second);
                m_pending.erase(pending);
            } else {
                // The response beat the registration in request(): park it until the sender
                // gets a chance to pick it up.
                m_completed.emplace(data.stream_id, std::move(data));
                return;
            }
        }
        if (callback) {
            callback(std::move(data));
        }
    }

    /** @brief Deep-copies a live protocol response into owned `ResponseData`. */
    static ResponseData copy_response(const interfaces::io::IResponse& response)
    {
        ResponseData data;
        data.stream_id = response.get_stream_id();
        data.status = response.get_status();

        for (const auto& entry: response.get_headers()) {
            std::visit(
                [&data](const auto& field)
                {
                    if (!field) {
                        return;
                    }
                    using Field = std::remove_cvref_t<decltype(field)>;
                    if constexpr (
                        std::is_same_v<Field, std::shared_ptr<interfaces::io::HeaderField<true>>>
                    ) {
                        data.headers.emplace_back(
                            std::string{
                                interfaces::io::types::TokenCodec::to_string(field->get_name())
                            },
                            field->get_value()
                        );
                    } else {
                        data.headers.emplace_back(field->get_name(), field->get_value());
                    }
                },
                entry
            );
        }

        for (const std::byte byte: response.get_body()) {
            data.body.push_back(static_cast<char>(byte));
        }
        return data;
    }

    ClientOptions m_options;
    telemetry::Telemetry m_telemetry;
    contract::ContractGroup<> m_group;
    std::optional<contract::ContractThreadPool<>> m_pool;
    io::base::leverage::Leverager<io::base::leverage::Context> m_leverager;
    mutable std::mutex m_mutex;
    std::condition_variable m_connect_cv;
    std::unordered_map<std::uint32_t, ResponseCallback> m_pending;
    std::unordered_map<std::uint32_t, ResponseData> m_completed;
    bool m_connected{false};
    bool m_closed{false};
    // Declared last so it is destroyed first: the HTTP/2 client owns the dispatch callback
    // that captures `this`.
    std::unique_ptr<io::layer::http2::Client> m_http;
};

} // namespace protify
