module;

#include <cassert>
#include <cstdint>
#include <openssl/err.h>
#include <openssl/quic.h>
#include <openssl/ssl.h>
#include <utility>

#ifdef _WIN32

    #define _WINSOCK_DEPRECATED_NO_WARNINGS
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX

    #include <winsock2.h>
    #include <ws2tcpip.h>

#else

    #include <arpa/inet.h>
    #include <fcntl.h>
    #include <netdb.h>
    #include <netinet/tcp.h>
    #include <sys/ioctl.h>
    #include <sys/socket.h>
    #include <sys/types.h>

#endif

export module io_base_engine:sonic_endpoint;

import std;
import telemetry;
import :sonic_consts;
#ifdef _WIN32
import :sonic_win32;
#else
import :sonic_posix;
#endif

export namespace io::base::socket {

class Endpoint
{
public:
    /** @brief Builds an empty endpoint, port 0. */
    Endpoint(telemetry::TelemetryRef telemetry = {}) :
        m_port{0},
        m_telemetry{telemetry}
    {
    }

    /**
     * @brief Builds from an already-split address and port.
     * @param address host or IP portion.
     * @param port port number.
     */
    Endpoint(
        std::string_view address,
        std::uint16_t port,
        telemetry::TelemetryRef telemetry = {}
    ) :
        m_address{address},
        m_port{port},
        m_telemetry{telemetry}
    {
    }

    /**
     * @brief Parses `"host:port"`, splitting on the last colon.
     * @param address combined address string.
     * @warning Bad input terminates the process; bracketed IPv6 is unsupported.
     */
    Endpoint(std::string_view address, telemetry::TelemetryRef telemetry = {}) :
        m_telemetry{telemetry}
    {
        // Split on the last ':' — no colon at all, or a colon with nothing after it, both
        // mean there's no usable port here.
        const auto SEPARATOR = address.find_last_of(':');

        if (SEPARATOR == std::string_view::npos) {
            m_telemetry.event("socket.endpoint.invalid_address");
            m_telemetry.fatal("SocketLib", "invalid address");
        }
        if (SEPARATOR == address.size() - 1) {
            m_telemetry.event("socket.endpoint.missing_port");
            m_telemetry.fatal("SocketLib", "missing port");
        }

        m_address = address.substr(0, SEPARATOR);

        // Parse the tail as a numeric port — from_chars over ::stoi so we don't have to deal
        // with exceptions for a plain "is this actually a number" check.
        std::string_view port_view = address.substr(SEPARATOR + 1);
        std::uint16_t parsed_port = 0;

        auto [ptr, ec] =
            std::from_chars(port_view.data(), port_view.data() + port_view.size(), parsed_port);

        // Bad port string, out-of-range value, or anything else from_chars didn't like — all
        // fatal, no partial/best-effort port here.
        if (ec != std::errc{}) {
            if (ec == std::errc::invalid_argument) {
                m_telemetry.event("socket.endpoint.invalid_port_format");
                m_telemetry.fatal("SocketLib", "Invalid port format");
            } else if (ec == std::errc::result_out_of_range) {
                m_telemetry.event("socket.endpoint.port_too_large");
                m_telemetry.fatal("SocketLib", "port too large");
            }

            m_telemetry.event("socket.endpoint.port_parse_failed");
            m_telemetry.fatal("SocketLib", "Failed to parse port number");
        }

        m_port = parsed_port;
    }

    /**
     * @brief Decodes a raw platform sockaddr.
     * @param address caller-owned sockaddr, read during the call.
     * @warning Null or unsupported family terminates the process.
     */
    Endpoint(const SOCKADDR* address, telemetry::TelemetryRef telemetry = {}) :
        m_telemetry{telemetry}
    {
        // Nothing to decode from a null pointer, straight fatal.
        if (address == nullptr) {
            m_telemetry.event("socket.endpoint.null_address");
            m_telemetry.fatal("SocketLib", "Null address passed to Endpoint");
            return;
        }

        // Decode the raw bytes per address family — IPv4 and IPv6 need different struct
        // layouts and different string-conversion calls (inet_ntoa vs inet_ntop).
        switch (address->sa_family) {
            case AF_INET:
                {
                    const auto* addr = reinterpret_cast<const SOCKADDR_IN*>(address);
                    m_address = inet_ntoa(
                        addr->sin_addr
                    ); // NOLINT(concurrency-mt-unsafe) — inet_ntoa uses a static buffer; switching
                       // to inet_ntop would change behavior/API and isn't a mechanical fix
                    m_port = ntohs(addr->sin_port);
                    break;
                }
            case AF_INET6:
                {
                    const auto* addr = reinterpret_cast<const sockaddr_in6*>(address);
                    char buf[INET6_ADDRSTRLEN];
                    m_address = inet_ntop(
                        AF_INET6,
                        &addr->sin6_addr,
                        buf,
                        sizeof(buf)
                    ); // FIXME(clang-tidy): array-to-pointer decay
                    m_port = ntohs(addr->sin6_port);
                    break;
                }
            default:
                {
                    m_telemetry.event("socket.endpoint.unsupported_family");
                    m_telemetry.fatal("SocketLib", "Unsupported address family");
                }
        }

        // Belt and suspenders — if the family-specific conversion above somehow left the
        // address empty, don't hand back a half-built Endpoint.
        if (m_address.empty()) {
            m_telemetry.event("socket.endpoint.address_conversion_failed");
            m_telemetry.fatal("SocketLib", "Failed to convert address to string");
        }
    }

    /**
     * @brief Formats back to `"host:port"`.
     * @return the string, or a placeholder when formatting throws.
     */
    [[nodiscard]] std::string to_string() const noexcept
    {
        try {
            return std::format("{}:{}", m_address, m_port);
        } catch (const std::exception& e) {
            // Avoid another std::format() call here — it's what just failed, so build the
            // fallback with plain concatenation instead.
            return std::string{"<endpoint format failed: "} + e.what() + ">";
        }
    }

    /** @brief Returns the host portion. */
    [[nodiscard]] const std::string& get_address() const noexcept
    {
        return m_address;
    }

    /** @brief Returns the port. */
    [[nodiscard]] const std::uint16_t& get_port() const noexcept
    {
        return m_port;
    }

private:
    std::string m_address;
    std::uint16_t m_port;
    telemetry::TelemetryRef m_telemetry;
};

} // namespace io::base::socket
