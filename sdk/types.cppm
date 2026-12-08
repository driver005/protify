export module protify:types;

import std;
import interfaces;

export namespace protify {

using Method = interfaces::io::types::Method;
using Status = interfaces::io::types::Status;
using Token = interfaces::io::types::Token;

/**
 * @brief Numeric helpers for HTTP status values.
 */
struct StatusInfo
{
    /**
     * @brief Numeric code for a status, for logging and comparisons.
     * @param status the status enum.
     * @return the underlying HTTP status code.
     */
    [[nodiscard]] static constexpr std::uint16_t code(Status status) noexcept
    {
        return std::to_underlying(status);
    }
};

using Header = std::pair<std::string, std::string>;

/**
 * @brief A fully copied HTTP response delivered to a client callback.
 *
 * The protocol layer owns the live `IResponse` only for the duration of the dispatch call, so
 * the SDK copies everything out before handing it to user code. Safe to keep, move across
 * threads, or store.
 */
struct ResponseData
{
    std::uint32_t stream_id{0};
    Status status{Status::OK};
    std::vector<Header> headers{};
    std::string body{};

    /**
     * @brief Looks up a header value by name (case-sensitive, matching the wire form).
     * @return the value, or an empty view when the header is not present.
     */
    [[nodiscard]] std::string_view header(std::string_view name) const noexcept
    {
        for (const auto& [key, value]: headers) {
            if (key == name) {
                return value;
            }
        }
        return {};
    }
};

/**
 * @brief Client callback: exactly one call per request, on a contract worker thread.
 *
 * Do not block inside it — blocking a worker stalls unrelated I/O on the same pool.
 */
using ResponseCallback = std::function<void(std::expected<ResponseData, std::string>)>;

struct ServerOptions
{
    std::string address{"127.0.0.1"};
    std::uint16_t port{8'443};
    /// PEM certificate path. Empty means the transport's generated `./server.crt`.
    std::string cert{};
    /// PEM private key path. Empty means the transport's generated `./server.key`.
    std::string key{};
    /// Worker thread count. Zero means `std::thread::hardware_concurrency()`.
    std::size_t threads{0};
};

struct ClientOptions
{
    std::string address{"127.0.0.1"};
    std::uint16_t port{8'443};
    /// Skip peer certificate verification (self-signed development certificates).
    bool verify_peer{false};
    /// How long construction may wait for the TLS handshake to finish.
    std::chrono::milliseconds connect_timeout{std::chrono::seconds{10}};
};

} // namespace protify
