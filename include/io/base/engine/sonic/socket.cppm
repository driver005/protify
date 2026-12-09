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

export module io_base_engine:sonic;

import std;
import error;
import telemetry;
import io_base_leverage;
import shared;
export import :sonic_consts;

#ifdef _WIN32
export import :sonic_win32;
#else
export import :sonic_posix;
#endif

class SSLAutoInitializer
{
public:
    /**
     * @brief Initializes OpenSSL once, before `main()` runs.
     * @throws std::runtime_error if either init call fails.
     * @warning A throw here happens during static init; there is no recovery path.
     */
    // noexcept: every throwing path below is caught internally and turned into an explicit,
    // logged std::terminate() (see the try/catch), so this constructor genuinely cannot let an
    // exception escape — which is what let AUTO_INIT below drop its
    // bugprone-throwing-static-initialization finding without any behavior change.
    SSLAutoInitializer() noexcept
    {
        // Everything below used to let a std::runtime_error escape straight out of static
        // initialization (before main() even runs), which is what
        // bugprone-throwing-static-initialization flags — an exception there can't be caught by
        // anything, it just hits the default terminate handler. Wrapped in try/catch so the
        // failure path is an explicit, logged std::terminate() instead of an implicit one; the
        // "program's toast either way" outcome documented above is unchanged.
        try {
            // Load the SSL string tables first, then the crypto side (ciphers, digests, config) —
            // both need to succeed before anything downstream can touch OpenSSL safely.
            int ssl_init = OPENSSL_init_ssl(
                OPENSSL_INIT_LOAD_SSL_STRINGS | OPENSSL_INIT_LOAD_CRYPTO_STRINGS,
                nullptr
            );

            int crypto_init = OPENSSL_init_crypto(
                OPENSSL_INIT_LOAD_CONFIG | OPENSSL_INIT_ADD_ALL_CIPHERS |
                    OPENSSL_INIT_ADD_ALL_DIGESTS,
                nullptr
            );

            // Either init call returning 0 means OpenSSL never came up — nothing to do but bail.
            if (ssl_init == 0 || crypto_init == 0) {
                throw std::runtime_error(
                    "Failed to initialize OpenSSL libraries (Fatal - plesae check "
                    "online or create a new issue)"
                );
                ERR_print_errors_fp(stderr);
            }
            std::println("OpenSSL libraries initialized successfully (DevInfo)");
        } catch (const std::exception& caught_error) {
            // The diagnostic print itself could in theory throw (format/allocation failure);
            // swallow that too so this constructor can never let anything past std::terminate()
            // below — this catch block already means the whole program is toast either way, per
            // the class-level @warning above.
            try {
                std::println(
                    stderr,
                    "Fatal: OpenSSL static initialization failed: {}",
                    caught_error.what()
                );
            } catch (...) { // NOLINT(bugprone-empty-catch) — best-effort diagnostic only,
                            // std::terminate() below fires unconditionally either way
                // Best-effort diagnostic only — terminate() below fires regardless.
            }
            std::terminate();
        }
    }
};

static const SSLAutoInitializer AUTO_INIT;

export namespace io::base::socket {

enum class Protocol : std::uint8_t
{
    TCP = 0,
    UDP = 1,
    TLS = 2,
    QUIC = 3
};
enum class WaitMode : std::uint8_t
{
    AS_SOON_AS_ARRIVED,
    WAIT_FOR_WHOLE_MESSAGE
};

struct WaitModeInfo
{
    [[nodiscard]] static constexpr bool is_waiting(WaitMode mode) noexcept
    {
        return mode == WaitMode::WAIT_FOR_WHOLE_MESSAGE;
    }
};

class AddressInfo
{
public:
    /** @brief Zero-value address storage. */
    AddressInfo() :
        m_adrinf{}
    {
    }

    /**
     * @brief Stores address bytes and their length together.
     * @param adrinf raw storage to copy in.
     * @param sock_size actual length within `adrinf`.
     */
    void set(const sockaddr_storage& adrinf, socklen_t& sock_size)
    {
        m_adrinf = adrinf;
        m_sock_size = sock_size;
    }

    /**
     * @brief Stores only the address bytes.
     * @param adrinf raw storage to copy in.
     */
    void set_data(const sockaddr_storage& adrinf)
    {
        m_adrinf = adrinf;
    }

    /**
     * @brief Stores only the address length.
     * @param sock_size new length.
     */
    void set_size(const socklen_t& sock_size)
    {
        m_sock_size = sock_size;
    }

    /** @brief Returns the raw address bytes. */
    [[nodiscard]] const sockaddr_storage& get_data() const noexcept
    {
        return m_adrinf;
    }

    /** @brief Returns mutable address storage. */
    sockaddr_storage& get_data() noexcept
    {
        return m_adrinf;
    }

    /** @brief Returns the stored address length. */
    [[nodiscard]] const socklen_t& get_size() const noexcept
    {
        return m_sock_size;
    }

    /** @brief Returns mutable address length. */
    socklen_t& get_size() noexcept
    {
        return m_sock_size;
    }

private:
    sockaddr_storage m_adrinf;
    socklen_t m_sock_size{0};
};

enum class Event : std::uint8_t
{
    READ = 0x1,
    WRITE = 0x2,
    EXCEPT = 0x4
};

class Endpoint
{
public:
    /** @brief Builds an empty endpoint, port 0. */
    Endpoint() :
        m_port{0}
    {
    }

    /**
     * @brief Builds from an already-split address and port.
     * @param address host or IP portion.
     * @param port port number.
     */
    Endpoint(std::string_view address, std::uint16_t port) :
        m_address{address},
        m_port{port}
    {
    }

    /**
     * @brief Parses `"host:port"`, splitting on the last colon.
     * @param address combined address string.
     * @warning Bad input terminates the process; bracketed IPv6 is unsupported.
     */
    Endpoint(std::string_view address)
    {
        // Split on the last ':' — no colon at all, or a colon with nothing after it, both
        // mean there's no usable port here.
        const auto SEPARATOR = address.find_last_of(':');

        if (SEPARATOR == std::string_view::npos) {
            telemetry::otel.event("socket.endpoint.invalid_address");
            telemetry::fatal("SocketLib", "invalid address");
        }
        if (SEPARATOR == address.size() - 1) {
            telemetry::otel.event("socket.endpoint.missing_port");
            telemetry::fatal("SocketLib", "missing port");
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
                telemetry::otel.event("socket.endpoint.invalid_port_format");
                telemetry::fatal("SocketLib", "Invalid port format");
            } else if (ec == std::errc::result_out_of_range) {
                telemetry::otel.event("socket.endpoint.port_too_large");
                telemetry::fatal("SocketLib", "port too large");
            }

            telemetry::otel.event("socket.endpoint.port_parse_failed");
            telemetry::fatal("SocketLib", "Failed to parse port number");
        }

        m_port = parsed_port;
    }

    /**
     * @brief Decodes a raw platform sockaddr.
     * @param address caller-owned sockaddr, read during the call.
     * @warning Null or unsupported family terminates the process.
     */
    Endpoint(const SOCKADDR* address)
    {
        // Nothing to decode from a null pointer, straight fatal.
        if (address == nullptr) {
            telemetry::otel.event("socket.endpoint.null_address");
            telemetry::fatal("SocketLib", "Null address passed to Endpoint");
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
                    telemetry::otel.event("socket.endpoint.unsupported_family");
                    telemetry::fatal("SocketLib", "Unsupported address family");
                }
        }

        // Belt and suspenders — if the family-specific conversion above somehow left the
        // address empty, don't hand back a half-built Endpoint.
        if (m_address.empty()) {
            telemetry::otel.event("socket.endpoint.address_conversion_failed");
            telemetry::fatal("SocketLib", "Failed to convert address to string");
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
};

enum class VALUES : std::int8_t
{
    ERRORED = 0x0,
    VALID = 0x1,
    CLEANLY_DISCONNECTED = 0x2,
    NON_BLOCKING_WOULD_HAVE_BLOCKED = 0x3,
    TIMED_OUT = 0x4
};

class SocketStatus
{
public:
    /** @brief Defaults to ERRORED, not a valid-looking zero state. */
    SocketStatus() :
        m_value(VALUES::ERRORED)
    {
    }

    /**
     * @brief Collapses success to VALID or ERRORED.
     * @param is_valid true maps to VALID.
     */
    SocketStatus(bool is_valid) :
        m_value(is_valid ? VALUES::VALID : VALUES::ERRORED)
    {
    }

    /**
     * @brief Wraps an exact status value.
     * @param value status to wrap.
     */
    SocketStatus(VALUES value) :
        m_value(value)
    {
    }

    /**
     * @brief Wraps a status plus the real OS or SSL error code.
     * @param value status tag.
     * @param error_code errno or SSL code, 0 if unknown.
     */
    SocketStatus(VALUES value, int error_code) :
        m_value(value),
        m_error_code(error_code)
    {
    }

    /** @brief Trivial value type; the destructor is all it needs. */
    ~SocketStatus() = default;

    /** @brief Trivially copyable; just a tag plus an int. */
    SocketStatus(const SocketStatus&) = default;
    /** @brief Trivially movable; same as the copy ctor. */
    SocketStatus(SocketStatus&&) = default;
    /** @brief Trivially copy-assignable. */
    SocketStatus& operator=(const SocketStatus&) = default;
    /** @brief Trivially move-assignable. */
    SocketStatus& operator=(SocketStatus&&) = default;

    /**
     * @brief Truthy for positive status values.
     * @return true only for positive states such as VALID.
     */
    operator bool() const noexcept
    {
        return std::to_underlying(m_value) > 0;
    }

    /** @brief Returns the raw status code. */
    [[nodiscard]] std::int8_t get_value() const noexcept
    {
        return std::to_underlying(m_value);
    }

    /**
     * @brief Compares against an exact `VALUES`.
     * @param val status to compare against.
     * @return true on an exact match.
     */
    bool operator==(VALUES val) const noexcept
    {
        return m_value == val;
    }

    /** @brief Reports exact success. */
    [[nodiscard]] bool is_valid() const noexcept
    {
        return m_value == VALUES::VALID;
    }

    /** @brief Reports a hard failure. */
    [[nodiscard]] bool is_errored() const noexcept
    {
        return m_value == VALUES::ERRORED;
    }

    /** @brief Reports a graceful peer disconnect. */
    [[nodiscard]] bool is_cleanly_disconnected() const noexcept
    {
        return m_value == VALUES::CLEANLY_DISCONNECTED;
    }

    /**
     * @brief Reports a would-block result.
     * @return true when retry or re-arm is needed.
     */
    [[nodiscard]] bool would_have_blocked() const noexcept
    {
        return m_value == VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED;
    }

    /** @brief Reports a timeout. */
    [[nodiscard]] bool is_timed_out() const noexcept
    {
        return m_value == VALUES::TIMED_OUT;
    }

    /** @brief Returns the wrapped status enum. */
    [[nodiscard]] const VALUES& get_status() const noexcept
    {
        return m_value;
    }

    /** @brief Returns a mutable status enum. */
    VALUES& get_status() noexcept
    {
        return m_value;
    }

    /**
     * @brief Returns the OS or SSL error code behind the status.
     * @return the code, or 0 when none was attached.
     */
    [[nodiscard]] int get_error_code() const noexcept
    {
        return m_error_code;
    }

private:
    VALUES m_value;
    int m_error_code{0};
};

template<Protocol Protocol, bool RootSocket = false>
class Socket
{
public:
    /**
     * @brief Builds an invalid, empty socket.
     * @note Gives accept paths something to return on failure.
     */
    Socket() :
        m_socket{INVALID_SOCKET},
        m_ssl{nullptr},
        m_ssl_ctx{nullptr},
        m_bio{nullptr},
        m_address_info_hint{},
        m_address_info_result{nullptr},
        m_socket_address_info{nullptr},
        m_socket_input_buffer{},
        m_socket_input_buffer_length{0},
        m_leverager{std::nullopt},
        m_ktls_tx{false},
        m_ktls_rx{false},
        m_os{}
    {
    }

    /**
     * @brief Resolves `endpoint` and opens a raw socket.
     * @param endpoint host and port to resolve.
     * @param leverager async engine, required for every `async_*` call.
     * @warning Failures only log; check `is_valid()` afterwards.
     */
    Socket(
        Endpoint endpoint,
        std::optional<std::reference_wrapper<leverage::Leverager<leverage::Context>>> leverager =
            std::nullopt
    ) :
        m_socket{INVALID_SOCKET},
        m_ssl{nullptr},
        m_ssl_ctx{nullptr},
        m_bio{nullptr},
        m_endpoint{std::move(endpoint)},
        m_address_info_hint{},
        m_address_info_result{nullptr},
        m_socket_address_info{nullptr},
        m_socket_input_buffer{},
        m_socket_input_buffer_length{0},
        m_leverager{leverager},
        m_ktls_tx{false},
        m_ktls_rx{false},
        m_os{}
    {
        init_address_info();

        // Don't use AI_ADDRCONFIG if connecting to loopback
        // See https://fedoraproject.org/wiki/QA/Networking/NameResolution/ADDRCONFIG
        const std::string& address = m_endpoint.get_address();
        if (address == "localhost" || address == "localhost.localdomain" ||
            address == "localhost6" || address == "localhost6.localdomain6" ||
            address == "127.0.0.1" || address == "::1") {
            m_address_info_hint.ai_flags = 0;
        }

        // Resolve host:port into every candidate address the resolver can find.
        if (getaddrinfo(
                address.data(),
                std::to_string(m_endpoint.get_port()).data(),
                &m_address_info_hint,
                &m_address_info_result
            ) != 0) {
            telemetry::error("SocketLib", "resolve failed");
            telemetry::otel.event("socket.resolve_failed", {{"address", address}});
        }

        // Walk the resolved list and open a raw socket against the first address family that
        // actually works — no cap, we don't try to connect yet, just get an fd open.
        for (addrinfo* addr = m_address_info_result; addr != nullptr; addr = addr->ai_next) {
            m_socket = ::socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
            if (m_socket != INVALID_SOCKET) {
                m_socket_address_info = addr;
                break;
            }
        }

        if (m_socket == INVALID_SOCKET) {
            telemetry::error("SocketLib", "socket create failed");
            telemetry::otel.event("socket.create_failed");
        } else {
            telemetry::debug(
                "SocketLib",
                "socket {} created for endpoint {}:{}",
                m_socket,
                m_endpoint.get_address(),
                m_endpoint.get_port()
            );
        }
    }

    /**
     * @brief Wraps an already-open plain socket.
     * @param nativ handle whose ownership moves in.
     * @param endpoint peer endpoint.
     * @param leverager async engine, optional.
     */
    Socket(
        SOCKET nativ,
        Endpoint endpoint,
        std::optional<std::reference_wrapper<leverage::Leverager<leverage::Context>>> leverager =
            std::nullopt
    ) :
        m_socket{nativ},
        m_ssl{nullptr},
        m_ssl_ctx{nullptr},
        m_bio{nullptr},
        m_endpoint{std::move(endpoint)},
        m_address_info_hint{},
        m_address_info_result{nullptr},
        m_socket_address_info{nullptr},
        m_socket_input_buffer{},
        m_socket_input_buffer_length{0},
        m_leverager{leverager},
        m_ktls_tx{false},
        m_ktls_rx{false},
        m_os{}
    {
        init_address_info();
        telemetry::debug(
            "SocketLib",
            "socket {} created for endpoint {}:{}",
            nativ,
            m_endpoint.get_address(),
            m_endpoint.get_port()
        );
    }

    /**
     * @brief Wraps a socket plus its built SSL object.
     * @param nativ handle whose ownership moves in.
     * @param ssl SSL object owned from here on.
     * @param endpoint peer endpoint.
     * @param leverager async engine, optional.
     */
    Socket(
        SOCKET nativ,
        SSL* ssl,
        Endpoint endpoint,
        std::optional<std::reference_wrapper<leverage::Leverager<leverage::Context>>> leverager =
            std::nullopt
    ) :
        m_socket{nativ},
        m_ssl{ssl},
        m_ssl_ctx{nullptr},
        m_bio{nullptr},
        m_endpoint{std::move(endpoint)},
        m_address_info_hint{},
        m_address_info_result{nullptr},
        m_socket_address_info{nullptr},
        m_socket_input_buffer{},
        m_socket_input_buffer_length{0},
        m_leverager{leverager},
        m_ktls_tx{false},
        m_ktls_rx{false},
        m_os{}
    {
        init_address_info();
        telemetry::debug(
            "SocketLib",
            "socket {} created for endpoint {}:{}",
            nativ,
            m_endpoint.get_address(),
            m_endpoint.get_port()
        );
    }

    /**
     * @brief Wraps a QUIC connection over a shared UDP fd.
     * @warning `m_endpoint{nullptr}` terminates the process, so this always crashes.
     * @param nativ shared socket handle.
     * @param ssl SSL object owned from here on.
     * @param leverager async engine, optional.
     */
    Socket(
        SOCKET nativ,
        SSL* ssl,
        std::optional<std::reference_wrapper<leverage::Leverager<leverage::Context>>> leverager =
            std::nullopt
    ) :
        m_socket{nativ},
        m_ssl{ssl},
        m_ssl_ctx{nullptr},
        m_bio{nullptr},
        m_endpoint{nullptr},
        m_address_info_hint{},
        m_address_info_result{nullptr},
        m_socket_address_info{nullptr},
        m_socket_input_buffer{},
        m_socket_input_buffer_length{0},
        m_leverager{leverager},
        m_ktls_tx{false},
        m_ktls_rx{false},
        m_os{}
    {
        init_address_info();
        telemetry::debug("SocketLib", "socket {} created (QUIC, shared UDP)", nativ);
    }

    /** @brief Deleted; copying would double-own and double-close the fd. */
    Socket(const Socket&) = delete;
    /** @brief Deleted; mirrors the copy ctor. */
    Socket& operator=(const Socket&) = delete;

    /**
     * @brief Steals every handle and leaves `other` invalid.
     * @param other socket moved from.
     */
    Socket(Socket&& other) noexcept :
        m_socket{other.m_socket},
        m_ssl{other.m_ssl},
        m_ssl_ctx{other.m_ssl_ctx},
        m_bio{other.m_bio},
        m_endpoint{std::move(other.m_endpoint)},
        m_address_info_hint{other.m_address_info_hint},
        m_address_info_result{other.m_address_info_result},
        m_socket_address_info{other.m_socket_address_info},
        m_socket_input_buffer{other.m_socket_input_buffer},
        m_socket_input_buffer_length{other.m_socket_input_buffer_length},
        m_leverager{other.m_leverager},
        m_ktls_tx{other.m_ktls_tx},
        m_ktls_rx{other.m_ktls_rx},
        m_os{other.m_os}
    {
        other.m_socket = INVALID_SOCKET;
        other.m_ssl = nullptr;
        other.m_ssl_ctx = nullptr;
        other.m_bio = nullptr;
        other.m_address_info_result = nullptr;
        other.m_socket_address_info = nullptr;
    }

    /**
     * @brief Move-assign, leaving `other` invalid.
     * @warning Does not release existing resources first, so this leaks onto a live socket.
     * @param other socket moved from.
     * @return `*this`.
     */
    Socket& operator=(Socket&& other) noexcept
    {
        // Self-assignment would otherwise steal our own fields and then null them out from
        // under ourselves — guard it out.
        if (this != &other) {
            // Steal every handle/field from `other`...
            m_socket = other.m_socket;
            m_ssl = other.m_ssl;
            m_ssl_ctx = other.m_ssl_ctx;
            m_bio = other.m_bio;
            m_endpoint = std::move(other.m_endpoint);
            m_address_info_hint = other.m_address_info_hint;
            m_address_info_result = other.m_address_info_result;
            m_socket_address_info = other.m_socket_address_info;
            m_socket_input_buffer = other.m_socket_input_buffer;
            m_socket_input_buffer_length = other.m_socket_input_buffer_length;
            m_leverager = other.m_leverager;
            m_ktls_tx = other.m_ktls_tx;
            m_ktls_rx = other.m_ktls_rx;
            m_os = other.m_os;

            // ...then reset `other` so its dtor won't double-close what we just took ownership of.
            other.m_socket = INVALID_SOCKET;
            other.m_ssl = nullptr;
            other.m_ssl_ctx = nullptr;
            other.m_bio = nullptr;
            other.m_address_info_result = nullptr;
            other.m_socket_address_info = nullptr;
            other.m_leverager = std::nullopt;
        }
        return *this;
    }

    /**
     * @brief Closes the socket and frees SSL, BIO, and addrinfo state.
     * @note Non-root QUIC connections share the fd and skip cleanup.
     */
    ~Socket()
    {
        // Non-root QUIC connections share their fd with the root socket — skip cleanup
        // entirely so we don't pull the rug out from other connections on that fd.
        if constexpr (Protocol != Protocol::QUIC || RootSocket) {
            sync_close();
            if (m_address_info_result != nullptr) {
                freeaddrinfo(m_address_info_result);
            }
        }
    }

    /**
     * @brief Toggles non-blocking mode.
     * @param non_blocking true enables it.
     */
    void set_non_blocking(bool non_blocking = true) const
    {
        set_non_blocking_impl(m_socket, non_blocking);
    }

    /**
     * @brief Sets or clears `SO_REUSEADDR`.
     * @param reuse true allows rebinding a TIME_WAIT address.
     */
    void set_reuse_address(bool reuse = true) const
    {
        int optval = reuse ? 1 : 0;
        if (setsockopt(
                m_socket,
                SOL_SOCKET,
                SO_REUSEADDR,
                reinterpret_cast<char*>(&optval), // FIXME(clang-tidy): reinterpret_cast usage
                sizeof(optval)
            ) != 0) {
            telemetry::error("SocketLib", "Failed to set SO_REUSEADDR");
            telemetry::otel.event(
                "socket.set_reuse_address_failed",
                {{"fd", std::to_string(m_socket)}}
            );
        }

        telemetry::debug(
            "SocketLib",
            "socket {} SO_REUSEADDR set to {} (allow rebind to a recently-used "
            "local address without waiting out TIME_WAIT)",
            m_socket,
            reuse
        );
    }

    /**
     * @brief Sets or clears `SO_BROADCAST`.
     * @param broadcast true allows broadcast sends.
     */
    void set_broadcast(bool broadcast = true) const
    {
        int optval = broadcast ? 1 : 0;
        if (setsockopt(
                m_socket,
                SOL_SOCKET,
                SO_BROADCAST,
                reinterpret_cast<char*>(&optval), // FIXME(clang-tidy): reinterpret_cast usage
                sizeof(optval)
            ) != 0) {
            telemetry::error("SocketLib", "Failed to set SO_BROADCAST");
            telemetry::otel.event(
                "socket.set_broadcast_failed",
                {{"fd", std::to_string(m_socket)}}
            );
        }

        telemetry::debug(
            "SocketLib",
            "socket {} SO_BROADCAST set to {} (allow sending to a broadcast address)",
            m_socket,
            broadcast
        );
    }

    /**
     * @brief Sets or clears `TCP_NODELAY`, a no-op off TCP.
     * @param no_delay true disables Nagle's algorithm.
     */
    void set_tcp_no_delay(bool no_delay = true) const
    {
        // TCP_NODELAY only makes sense over an actual TCP stream — no-ops (compiles out) for
        // UDP/QUIC.
        if constexpr (Protocol == Protocol::TCP || Protocol == Protocol::TLS) {
            int optval = no_delay ? 1 : 0;
            if (setsockopt(
                    m_socket,
                    IPPROTO_TCP,
                    TCP_NODELAY,
                    reinterpret_cast<char*>(&optval), // FIXME(clang-tidy): reinterpret_cast usage
                    sizeof(optval)
                ) != 0) {
                telemetry::error("SocketLib", "Failed to set TCP_NODELAY");
                telemetry::otel.event(
                    "socket.set_tcp_no_delay_failed",
                    {{"fd", std::to_string(m_socket)}}
                );
            }

            telemetry::debug(
                "SocketLib",
                "socket {} TCP_NODELAY set to {} (disable Nagle: send small "
                "writes immediately instead of coalescing)",
                m_socket,
                no_delay
            );
        }
    }

    /**
     * @brief Queries `SO_ERROR` for a pending async error.
     * @warning Falls off the end without returning, so the result is undefined.
     * @return undefined; see the warning.
     */
    [[nodiscard]] SocketStatus get_status() const
    {
        int error = 0;
        socklen_t len = sizeof(error);
        if (getsockopt(
                m_socket,
                SOL_SOCKET,
                SO_ERROR,
                reinterpret_cast<char*>(&error),
                &len
            ) != // FIXME(clang-tidy): reinterpret_cast usage
            0) {
            telemetry::error("SocketLib", "Failed to get socket status");
            telemetry::otel.event("socket.get_status_failed", {{"fd", std::to_string(m_socket)}});
        }

        telemetry::debug(
            "SocketLib",
            "socket {} status check, pending SO_ERROR={}",
            m_socket,
            error
        );
    }

    /**
     * @brief Generates a self-signed cert and key via the `openssl` CLI.
     * @warning Interpolates paths into `std::system()`; never feed untrusted input.
     * @param cert_path cert destination.
     * @param key_path key destination.
     */
    void generate_certificate(std::string_view cert_path, std::string_view key_path)
    {
        // Both files already on disk — nothing to regenerate, bounce out early.
        if (std::filesystem::exists(key_path) && std::filesystem::exists(cert_path)) {
            telemetry::debug("Security", "SSL material already exists, skipping generation.");
            return;
        }

        // Shell out to the openssl CLI to mint a fresh self-signed cert+key pair.
        std::string command = std::format(
            "openssl req -x509 -newkey rsa:2048 -keyout {} -out {} "
            "-days 365 -nodes -subj '/CN=localhost'",
            key_path,
            cert_path
        );

        telemetry::debug("Security", "Generating new SSL material...");

        int result = std::system(
            command.c_str()
        ); // NOLINT(bugprone-command-processor,concurrency-mt-unsafe) — shelling out to the openssl
           // CLI is the intended behavior here; replacing std::system() with exec()/posix_spawn()
           // would be a real redesign, not a mechanical fix

        // Only trust it if the command exited clean AND the cert actually landed with content —
        // a zero exit code alone isn't proof the file's good.
        if (result == 0 && std::filesystem::exists(cert_path) &&
            std::filesystem::file_size(cert_path) > 0) {
            telemetry::debug("SocketLib", "SSL material generated (self-signed cert + key)");
        } else {
            telemetry::otel.event("socket.tls.generate_material_failed");
            telemetry::fatal("SocketLib", "Failed to generate SSL material via OpenSSL CLI.");
        }
    }

    /**
     * @brief Loads and validates a cert chain and key into `m_ssl_ctx`.
     * @warning Paths must be NUL-terminated; `string_view::data()` is not.
     * @param cert_file PEM chain path.
     * @param key_file PEM key path.
     * @return true on a clean load; other protocols terminate the process.
     */
    bool load_certificate(std::string_view cert_file, std::string_view key_file)
    {
        if constexpr (Protocol == Protocol::TLS || Protocol == Protocol::QUIC) {
            if (m_ssl_ctx == nullptr) {
                telemetry::otel.event("socket.tls.context_not_initialized");
                telemetry::fatal(
                    "SocketLib",
                    "SSL context is not initialized, cannot load certificate"
                );
            }
            // Load the cert chain first — bail on any single step failing instead of trying
            // the rest with a half-configured context.
            if (SSL_CTX_use_certificate_chain_file(m_ssl_ctx, std::string(cert_file).c_str()) !=
                1) {
                char err_buf[256];
                ERR_error_string_n(
                    ERR_get_error(),
                    err_buf,
                    sizeof(err_buf)
                ); // FIXME(clang-tidy): array-to-pointer decay
                telemetry::error("SocketLib", "Failed to load chain: {}", err_buf);
                telemetry::otel.event(
                    "socket.tls.load_chain_failed",
                    {{"error", std::string{err_buf}}}
                );
                return false;
            }
            // Then the private key that's supposed to go with it.
            if (SSL_CTX_use_PrivateKey_file(
                    m_ssl_ctx,
                    std::string(key_file).c_str(),
                    SSL_FILETYPE_PEM
                ) != 1) {
                char err_buf[256];
                ERR_error_string_n(
                    ERR_get_error(),
                    err_buf,
                    sizeof(err_buf)
                ); // FIXME(clang-tidy): array-to-pointer decay
                telemetry::error("SocketLib", "Failed to load key: {}", err_buf);
                telemetry::otel.event(
                    "socket.tls.load_key_failed",
                    {{"error", std::string{err_buf}}}
                );
                return false;
            }
            // Finally confirm the key actually matches the cert — loading two unrelated files
            // without this check would silently produce a broken TLS context.
            if (SSL_CTX_check_private_key(m_ssl_ctx) != 1) {
                char err_buf[256];
                ERR_error_string_n(
                    ERR_get_error(),
                    err_buf,
                    sizeof(err_buf)
                ); // FIXME(clang-tidy): array-to-pointer decay
                telemetry::error(
                    "SocketLib",
                    "Key/Cert Mismatch: Private key does not match public key. Detailed Error: {}",
                    err_buf
                );
                telemetry::otel.event(
                    "socket.tls.key_cert_mismatch",
                    {{"error", std::string{err_buf}}}
                );
                return false;
            }

            telemetry::debug(
                "SocketLib",
                "TLS cert chain '{}' and private key '{}' loaded",
                cert_file,
                key_file
            );
            return true;
        }

        telemetry::otel.event("socket.tls.load_certificate_unsupported_protocol");
        telemetry::fatal(
            "SocketLib",
            "Loading certificates is only supported for TLS and QUIC protocols"
        );
    }

    /**
     * @brief Binds to the resolved address and, for TLS, builds the server context.
     * @param allow_unauthorized TLS-only; skips peer verification.
     * @warning Disabling verification in production is a security hazard.
     */
    void bind([[maybe_unused]] bool allow_unauthorized = false)
    {
        if (m_socket_address_info == nullptr) {
            telemetry::error("SocketLib", "No valid address info to bind to");
            telemetry::otel.event("socket.bind.no_address_info");
        }

        // Raw bind() to the resolved local address — this part's the same for every protocol.
        if (::bind(m_socket, m_socket_address_info->ai_addr, m_socket_address_info->ai_addrlen) ==
            SOCKET_ERROR) {
            telemetry::error("SocketLib", "Failed to bind socket");
            telemetry::otel.event("socket.bind_failed", {{"fd", std::to_string(m_socket)}});
        }

        // TLS-only: stand up the server-side SSL context now that we've got a bound socket —
        // ALPN callback wiring, then peer-verification mode below.
        if constexpr (Protocol == Protocol::TLS) {
            m_ssl_ctx = SSL_CTX_new(TLS_server_method());
            if (m_ssl_ctx == nullptr) {
                telemetry::error("SocketLib", "Failed to create SSL context");
                telemetry::otel.event("socket.tls.create_context_failed", {{"site", "bind"}});
            }

            SSL_CTX_set_info_callback(
                m_ssl_ctx,
                [](const SSL* ssl, int where, int ret)
                {
                    if (where & SSL_CB_ALERT) {
                        const char* type = (where & SSL_CB_READ) ? "read" : "write";
                        telemetry::warning(
                            "SocketLib",
                            "SSL alert [{}] on socket {}: {} - {}",
                            type,
                            reinterpret_cast<const void*>(ssl),
                            SSL_alert_type_string_long(
                                ret
                            ), // FIXME(clang-tidy): reinterpret_cast usage
                            SSL_alert_desc_string_long(ret)
                        );
                        telemetry::otel.event(
                            "socket.tls.alert",
                            {{"direction", type},
                             {"alert_type", SSL_alert_type_string_long(ret)},
                             {"alert_desc", SSL_alert_desc_string_long(ret)}}
                        );
                    }
                }
            );

            // Only wire up ALPN negotiation if the caller actually configured protocols to
            // advertise — an empty wire format means "don't bother selecting anything".
            if (!m_alpn_wire_format.empty()) {
                // TODO: fix printing here
                telemetry::debug(
                    "SocketLib",
                    "ALPN protocols offered (wire format): {}",
                    m_alpn_wire_format
                );
                SSL_CTX_set_alpn_select_cb(
                    m_ssl_ctx,
                    [](SSL*,
                       const unsigned char** out,
                       unsigned char* outlen,
                       const unsigned char* client,
                       unsigned int inlen,
                       void* arg) -> int
                    {
                        auto& wire = *static_cast<std::vector<unsigned char>*>(arg);
                        if (SSL_select_next_proto(
                                const_cast<unsigned char**>(out),
                                outlen, // NOLINT(cppcoreguidelines-pro-type-const-cast) — OpenSSL's
                                        // ALPN callback signature fixes `out` as `const unsigned
                                        // char **`, but SSL_select_next_proto() requires a
                                        // non-const `unsigned char **`
                                wire.data(),
                                static_cast<unsigned int>(wire.size()),
                                client,
                                inlen
                            ) == OPENSSL_NPN_NEGOTIATED) {
                            return SSL_TLSEXT_ERR_OK;
                        }
                        return SSL_TLSEXT_ERR_NOACK;
                    },
                    &m_alpn_wire_format
                );
            }

            // Dev-mode escape hatch vs the real deal — skip peer cert verification entirely,
            // or require+verify one, per the caller's flag.
            if (allow_unauthorized) {
                SSL_CTX_set_verify(m_ssl_ctx, SSL_VERIFY_NONE, nullptr);
            } else {
                SSL_CTX_set_verify(
                    m_ssl_ctx,
                    SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT,
                    nullptr
                );
            }
            SSL_CTX_set_default_verify_paths(m_ssl_ctx);
        } else if constexpr (Protocol == Protocol::QUIC) {
            // QUIC needs its BIO wrapped around the now-bound UDP socket before listen() can
            // stand up the QUIC-flavored SSL_CTX on top of it.
            add_quic_bio();
        }

        telemetry::debug(
            "SocketLib",
            "socket {} bound to local address {}:{}",
            m_socket,
            m_endpoint.get_address(),
            m_endpoint.get_port()
        );
    }

    /**
     * @brief Joins a multicast group, UDP only.
     * @param endpoint group endpoint to join.
     * @param group source interface, empty for any.
     * @warning Non-UDP sockets terminate the process.
     */
    void join(const Endpoint& endpoint, std::string_view group = "")
    {
        // UDP-only motion — multicast groups don't mean anything over a TCP/TLS/QUIC stream.
        if constexpr (Protocol != Protocol::UDP) {
            telemetry::otel.event("socket.multicast.join_unsupported_protocol");
            telemetry::fatal(
                "SocketLib",
                "Joining multicast groups is only supported for UDP protocol"
            );
        }

        // Resolve the multicast group address itself (numeric-only, no DNS lookup needed here).
        addrinfo* multicast_addr_info{};
        addrinfo* local_addr_info{};
        addrinfo hints = {};
        hints.ai_family = PF_UNSPEC;
        hints.ai_flags = AI_NUMERICHOST;
        if (getaddrinfo(endpoint.get_address().data(), nullptr, &hints, &multicast_addr_info) !=
            0) {
            telemetry::error("SocketLib", "Failed to resolve multicast group address");
            telemetry::otel.event("socket.multicast.resolve_group_failed");
        }

        // Now resolve a local bind address matching the group's address family and the target
        // port — this is what we'll actually open+bind a socket on.
        hints.ai_family = multicast_addr_info->ai_family;
        hints.ai_socktype = SOCK_DGRAM;
        hints.ai_flags = AI_PASSIVE;
        if (getaddrinfo(
                nullptr,
                std::to_string(endpoint.get_port()).data(),
                &hints,
                &local_addr_info
            ) != 0) {
            telemetry::error("SocketLib", "Failed to resolve local address for multicast");
            telemetry::otel.event("socket.multicast.resolve_local_address_failed");
        }

        // Open the socket against the local address and bind it before touching multicast
        // membership — you can't join a group on a socket that isn't bound yet.
        m_socket = ::socket(
            local_addr_info->ai_family,
            local_addr_info->ai_socktype,
            local_addr_info->ai_protocol
        );
        if (m_socket == INVALID_SOCKET) {
            telemetry::error("SocketLib", "Failed to create socket for multicast");
            telemetry::otel.event("socket.multicast.create_socket_failed");
        } else {
            m_socket_address_info = local_addr_info;
        }

        bind();

        // Family-specific membership request — IPv4 and IPv6 use different mreq structs and
        // different setsockopt options, so the two branches can't be merged.
        if (multicast_addr_info->ai_family == AF_INET &&
            multicast_addr_info->ai_addrlen == sizeof(struct sockaddr_in)) {
            struct ip_mreq mreq{};

            std::memcpy(
                &mreq.imr_multiaddr,
                &reinterpret_cast<struct sockaddr_in*>(multicast_addr_info->ai_addr)
                     ->sin_addr, // FIXME(clang-tidy): reinterpret_cast usage
                sizeof(mreq.imr_multiaddr)
            );

            // No explicit source interface given — let the kernel pick via INADDR_ANY.
            if (group.empty()) {
                mreq.imr_interface.s_addr = htonl(INADDR_ANY);
            } else {
                mreq.imr_interface.s_addr = inet_addr(std::string(group).c_str());
            }

            if (setsockopt(
                    m_socket,
                    IPPROTO_IP,
                    IP_ADD_MEMBERSHIP,
                    reinterpret_cast<char*>(&mreq), // FIXME(clang-tidy): reinterpret_cast usage
                    sizeof(mreq)
                ) != 0) {
                telemetry::error("SocketLib", "Failed to join multicast group");
                telemetry::otel.event("socket.multicast.join_failed", {{"family", "inet"}});
            }
        } else if (
            multicast_addr_info->ai_family == AF_INET6 &&
            multicast_addr_info->ai_addrlen == sizeof(struct sockaddr_in6)
        ) {
            struct ipv6_mreq mreq6{};

            std::memcpy(
                &mreq6.ipv6mr_multiaddr,
                &reinterpret_cast<struct sockaddr_in6*>(multicast_addr_info->ai_addr)->sin6_addr,
                sizeof(mreq6.ipv6mr_multiaddr)
            );

            // IPv6 wants an interface index rather than an address — resolve the group string
            // and pull its scope id if one was given, else default to "any interface" (0).
            if (group.empty()) {
                mreq6.ipv6mr_interface = 0;
            } else {
                struct addrinfo* group_addr_info{};
                if (getaddrinfo(std::string(group).c_str(), nullptr, nullptr, &group_addr_info) !=
                    0) {
                    telemetry::error("SocketLib", "Failed to resolve group address for multicast");
                    telemetry::otel.event("socket.multicast.resolve_group_interface_failed");
                }

                mreq6.ipv6mr_interface =
                    reinterpret_cast<sockaddr_in6*>(group_addr_info->ai_addr)->sin6_scope_id;
                freeaddrinfo(group_addr_info);
            }

            if (setsockopt(
                    m_socket,
                    IPPROTO_IPV6,
                    IPV6_JOIN_GROUP,
                    reinterpret_cast<char*>(&mreq6),
                    sizeof(mreq6)
                ) != 0) { // FIXME(clang-tidy): reinterpret_cast usage
                telemetry::error("SocketLib", "Failed to join multicast group");
                telemetry::otel.event("socket.multicast.join_failed", {{"family", "inet6"}});
            }
        } else {
            telemetry::error("SocketLib", "Unsupported address family for multicast");
            telemetry::otel.event("socket.multicast.unsupported_family");
        }

        telemetry::debug(
            "SocketLib",
            "socket {} joined multicast group {} on {}:{}",
            m_socket,
            group.empty() ? "(default)" : group,
            endpoint.get_address(),
            endpoint.get_port()
        );

        freeaddrinfo(multicast_addr_info);
    }

    /**
     * @brief Starts listening, or sets up the QUIC server.
     * @warning The QUIC path proceeds with a null BIO when `add_quic_bio()` never ran.
     * @note UDP terminates the process.
     */
    void listen()
    {
        // Plain TCP/TLS listen — the SSL context for TLS was already stood up in bind().
        if constexpr (Protocol == Protocol::TCP || Protocol == Protocol::TLS) {
            if (::listen(m_socket, SOMAXCONN) == SOCKET_ERROR) {
                telemetry::error("SocketLib", "Failed to listen on socket");
                telemetry::otel.event("socket.listen_failed", {{"fd", std::to_string(m_socket)}});
            }
            telemetry::debug(
                "SocketLib",
                "socket {} listening for connections on {}:{}",
                m_socket,
                m_endpoint.get_address(),
                m_endpoint.get_port()
            );
        } else if constexpr (Protocol == Protocol::QUIC) {
            // QUIC has no real "listen" syscall — it's all built on top of the datagram BIO
            // set up earlier in bind(), so make sure that actually happened first.
            if (m_bio == nullptr) {
                telemetry::error("SocketLib", "BIO must be initialized before listening for QUIC");
                telemetry::otel.event("socket.quic.bio_not_initialized");
            }

            // Stand up a server-side QUIC SSL_CTX/SSL pair over that BIO.
            m_ssl_ctx = SSL_CTX_new(OSSL_QUIC_server_method());
            if (m_ssl_ctx == nullptr) {
                telemetry::error("SocketLib", "Failed to create SSL context for QUIC");
                telemetry::otel.event(
                    "socket.tls.create_context_failed",
                    {{"site", "listen_quic"}}
                );
            }

            SSL_CTX_set_info_callback(
                m_ssl_ctx,
                [](const SSL* ssl, int where, int ret)
                {
                    if (where & SSL_CB_ALERT) {
                        const char* type = (where & SSL_CB_READ) ? "read" : "write";
                        telemetry::warning(
                            "SocketLib",
                            "SSL alert [{}] on socket {}: {} - {}",
                            type,
                            reinterpret_cast<const void*>(ssl),
                            SSL_alert_type_string_long(
                                ret
                            ), // FIXME(clang-tidy): reinterpret_cast usage
                            SSL_alert_desc_string_long(ret)
                        );
                        telemetry::otel.event(
                            "socket.tls.alert",
                            {{"direction", type},
                             {"alert_type", SSL_alert_type_string_long(ret)},
                             {"alert_desc", SSL_alert_desc_string_long(ret)}}
                        );
                    }
                }
            );

            m_ssl = SSL_new(m_ssl_ctx);
            if (m_ssl == nullptr) {
                telemetry::error("SocketLib", "Failed to create SSL object for QUIC");
                telemetry::otel.event(
                    "socket.tls.create_ssl_object_failed",
                    {{"site", "listen_quic"}}
                );
            }

            // Wire the SSL object to the shared BIO and put it in server (accept) mode.
            SSL_set_bio(m_ssl, m_bio, m_bio);
            SSL_set_accept_state(m_ssl);

            telemetry::debug(
                "SocketLib",
                "socket {} listening for QUIC connections on {}:{}",
                m_socket,
                m_endpoint.get_address(),
                m_endpoint.get_port()
            );
        } else {
            telemetry::otel.event("socket.listen_unsupported_protocol");
            telemetry::fatal(
                "SocketLib",
                "Listen is only supported for TCP, TLS, and QUIC protocols"
            );
        }
    }

    /**
     * @brief Runs `select()` on this socket for the requested events.
     * @param event_mask `Event` bits for read, write, or except.
     * @param timeout_ms wait budget in milliseconds.
     * @return VALID when ready, TIMED_OUT, WOULD_HAVE_BLOCKED, or ERRORED.
     */
    [[nodiscard]] SocketStatus select(int event_mask, std::uint64_t timeout_ms) const noexcept
    {
        fd_set readfds;
        fd_set writefds;
        fd_set exceptfds;

        fd_set* p_read = nullptr;
        fd_set* p_write = nullptr;
        fd_set* p_except = nullptr;

        // Only build (and watch) the fd_sets for whichever directions the caller's bitmask
        // actually asked for — select() wants nullptr for the ones we're not watching.
        if ((event_mask & std::to_underlying(Event::READ)) != 0) {
            FD_ZERO(&readfds);
            FD_SET(m_socket, &readfds);
            p_read = &readfds;
        }
        if ((event_mask & std::to_underlying(Event::WRITE)) != 0) {
            FD_ZERO(&writefds);
            FD_SET(m_socket, &writefds);
            p_write = &writefds;
        }
        if ((event_mask & std::to_underlying(Event::EXCEPT)) != 0) {
            FD_ZERO(&exceptfds);
            FD_SET(m_socket, &exceptfds);
            p_except = &exceptfds;
        }

        struct timeval tv{};
        tv.tv_sec = static_cast<decltype(tv.tv_sec)>(timeout_ms / 1'000);
        tv.tv_usec = static_cast<decltype(tv.tv_usec)>((timeout_ms % 1'000) * 1'000);

        // Three-way outcome: real failure, timeout with nothing ready, or the fd's actually
        // ready — each maps to a different SocketStatus.
        int result = ::select(static_cast<int>(m_socket + 1), p_read, p_write, p_except, &tv);
        if (result < 0) {
            const auto ERR = get_error_code();
            if (ERR == EINTR || ERR == EAGAIN || ERR == EWOULDBLOCK) {
                telemetry::warning("SocketLib", "socket {} select blocked/interrupted", m_socket);
                telemetry::otel.event(
                    "socket.select.blocked_interrupted",
                    {{"fd", std::to_string(m_socket)}}
                );
                return {VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED};
            }
            telemetry::warning(
                "SocketLib",
                "Critical failure in select() syscall with error code `{}`",
                ERR
            );
            telemetry::otel.event(
                "socket.select.failed",
                {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(ERR)}}
            );
            return {VALUES::ERRORED};
        }
        if (result == 0) {
            telemetry::warning("SocketLib", "socket {} select timeout {}ms", m_socket, timeout_ms);
            telemetry::otel.event(
                "socket.select.timeout",
                {{"fd", std::to_string(m_socket)}, {"timeout_ms", std::to_string(timeout_ms)}}
            );
            return {VALUES::TIMED_OUT};
        }

        telemetry::debug(
            "SocketLib",
            "socket {} select reports ready (a connection is pending to accept)",
            m_socket
        );
        return {VALUES::VALID};
    }

    /**
     * @brief Connects, trying each resolved address in turn.
     * @param timeout milliseconds per attempt, 0 to block forever.
     * @return VALID once connected and TLS-ready, ERRORED otherwise.
     * @note UDP terminates the process.
     */
    SocketStatus sync_connect(std::uint64_t timeout = 0)
    {
        if constexpr (
            Protocol == Protocol::TCP || Protocol == Protocol::TLS || Protocol == Protocol::QUIC
        ) {
            // Resolution failed in the ctor (getaddrinfo error) or no address family yielded an
            // open socket — m_address_info_result / m_socket_address_info are null. Bail cleanly
            // instead of dereferencing a null m_address_info_result in the fallback walk below.
            if (m_address_info_result == nullptr || m_socket_address_info == nullptr) {
                telemetry::error("SocketLib", "Failed to connect to any resolved address");
                telemetry::otel.event(
                    "socket.connect.all_addresses_failed",
                    {{"address", m_endpoint.get_address()}}
                );
                return {VALUES::ERRORED};
            }

            // Try the address the ctor already opened a socket against first — only fall back
            // to walking the rest of the resolved list if that one doesn't connect.
            auto* current = m_socket_address_info;
            if (connect<false>(current, timeout) != SocketStatus(VALUES::VALID)) {
                for (auto* addr = m_address_info_result->ai_next; addr != nullptr;
                     addr = addr->ai_next) {
                    // Already checked this one, skip it
                    if (addr == current) {
                        continue;
                    }
                    if (connect<true>(addr, timeout) == SocketStatus(VALUES::VALID)) {
                        break;
                    }
                }
            }

            if (m_socket == INVALID_SOCKET) {
                telemetry::error("SocketLib", "Failed to connect to any resolved address");
                telemetry::otel.event(
                    "socket.connect.all_addresses_failed",
                    {{"address", m_endpoint.get_address()}}
                );
                // No socket ever connected — bail here. Falling through would run the TLS/QUIC
                // handshake against an unconnected socket, producing a spurious
                // SSL_ERROR_SYSCALL/empty-error-queue "handshake failed" that hides the real
                // cause (nothing to connect to).
                return {VALUES::ERRORED};
            }

            // Raw TCP connect landed — now layer the TLS/QUIC handshake prep on top before
            // reporting success.
            if constexpr (Protocol == Protocol::TLS) {
                if (!setup_tls()) {
                    return {VALUES::ERRORED};
                }
            } else if constexpr (Protocol == Protocol::QUIC) {
                add_quic_bio();

                if (!setup_quic()) {
                    return {VALUES::ERRORED};
                }
            }

            telemetry::debug(
                "SocketLib",
                "socket {} connected {}:{}",
                m_socket,
                m_endpoint.get_address(),
                m_endpoint.get_port()
            );
            return {VALUES::VALID};
        } else {
            telemetry::otel.event("socket.connect_unsupported_protocol");
            telemetry::fatal("SocketLib", "Connect is only supported for TCP, TLS, QUIC protocols");
        }
    }

    /**
     * @brief Starts a non-blocking connect, re-arming per resolved address.
     * @param callback called once with the final status.
     * @param iflags forwarded to the leverager.
     * @warning Without a leverager this terminates the process.
     */
    // readability-function-cognitive-complexity: genuinely fixed, not NOLINT'd — the three
    // distinct outcomes of one re-arm attempt (connect landed, ran out of candidates, still got
    // candidates left) are now complete_async_connect(), report_final_async_connect_error(), and
    // reopen_socket_for_connect_retry(), private methods below. Logic, ordering, and the
    // retry/fallback behavior are unchanged — this is a straight mechanical split of the lambda
    // body into named steps.
    void async_connect(
        std::move_only_function<void(SocketStatus)> callback,
        std::uint8_t iflags = 0
    )
    {
        if constexpr (
            Protocol == Protocol::TCP || Protocol == Protocol::TLS || Protocol == Protocol::QUIC
        ) {
            if (m_leverager) {
                auto* current = (m_socket_address_info != nullptr) ? m_socket_address_info
                                                                   : m_address_info_result;

                set_non_blocking(true);

                auto attempt = std::make_shared<std::function<void(int)>>();
                *attempt = [this, current, callback = std::move(callback), iflags, attempt](
                               int res,
                               std::uint32_t
                           ) mutable
                {
                    // Connect landed — layer TLS/QUIC setup on top same as sync_connect(), then
                    // report success.
                    if (res == 0) {
                        complete_async_connect(current, callback);
                        return;
                    }

                    // This attempt failed — advance to the next resolved address. Ran out of
                    // candidates: classify the last error and report a final status.
                    current = current->ai_next;
                    if (!current) {
                        report_final_async_connect_error(res, callback);
                        return;
                    }

                    // close();

                    // Still got candidates left — open a fresh socket for the next address
                    // family and re-arm the async connect against it.
                    if (!reopen_socket_for_connect_retry(current)) {
                        callback(SocketStatus(VALUES::ERRORED));
                        return;
                    }

                    m_leverager->get()
                        .connect(m_socket, current->ai_addr, current->ai_addrlen, *attempt, iflags);
                };

                // Kick off the first attempt against the currently-open socket/address.
                m_leverager->get()
                    .connect(m_socket, current->ai_addr, current->ai_addrlen, *attempt, iflags);
            } else {
                telemetry::otel.event("socket.leverager_not_set", {{"site", "async_connect"}});
                telemetry::fatal(
                    "SocketLib",
                    "m_leverager is not set so async funtion calls cannot be used"
                );
            }
        }
    }

    /**
     * @brief Drives the TLS or QUIC handshake one step.
     * @param wait_for_write set to the direction to wait on when blocked.
     * @return VALID when done, WOULD_HAVE_BLOCKED to re-arm, ERRORED on failure.
     * @warning Plain TCP hits `telemetry::fatal` here, despite any older note saying otherwise.
     */
    SocketStatus sync_handshake(bool* wait_for_write = nullptr) noexcept
    {
        if constexpr (Protocol == Protocol::TLS || Protocol == Protocol::QUIC) {
            if (m_ssl == nullptr) {
                telemetry::warning("SocketLib", "SSL object is not initialized for handshake");
                telemetry::otel.event(
                    "socket.tls.ssl_not_initialized",
                    {{"site", "sync_handshake"}}
                );
                return {VALUES::ERRORED};
            }

            // Drive the handshake state machine forward one step.
            int ret = SSL_do_handshake(m_ssl);
            if (ret == 1) {
                // Done — for plain TLS (not QUIC, which handles its own record layer), check
                // whether the kernel actually took over TX/RX via kTLS offload.
                if constexpr (Protocol == Protocol::TLS) {
                    m_ktls_tx = BIO_get_ktls_send(SSL_get_wbio(m_ssl));
                    m_ktls_rx = BIO_get_ktls_recv(SSL_get_rbio(m_ssl));
                    if (m_ktls_tx) {
                        telemetry::debug("SocketLib", "socket {} kTLS TX active", m_socket);
                    } else {
                        telemetry::debug("SocketLib", "socket {} kTLS TX inactive", m_socket);
                    }
                    if (m_ktls_rx) {
                        telemetry::debug("SocketLib", "socket {} kTLS RX active", m_socket);
                    } else {
                        telemetry::debug("SocketLib", "socket {} kTLS RX inactive", m_socket);
                    }
                }
                telemetry::debug("SocketLib", "socket {} handshake done", m_socket);
                return {VALUES::VALID};
            }

            // Not done yet — tell the caller which direction to re-arm on (read or write)
            // depending on what OpenSSL says it's blocked waiting for.
            int err = SSL_get_error(m_ssl, ret);
            if (err == SSL_ERROR_WANT_READ) {
                if (wait_for_write != nullptr) {
                    *wait_for_write = false;
                }
                telemetry::debug(
                    "SocketLib",
                    "socket {} handshake wait-read (pending={} want={})",
                    m_socket,
                    SSL_pending(m_ssl),
                    SSL_want(m_ssl)
                );
                return {VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED};
            }
            if (err == SSL_ERROR_WANT_WRITE) {
                if (wait_for_write != nullptr) {
                    *wait_for_write = true;
                }
                telemetry::debug(
                    "SocketLib",
                    "socket {} handshake wait-write (pending={} want={})",
                    m_socket,
                    SSL_pending(m_ssl),
                    SSL_want(m_ssl)
                );
                return {VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED};
            }

            char err_buf[256];
            ERR_error_string_n(
                ERR_get_error(),
                err_buf,
                sizeof(err_buf)
            ); // FIXME(clang-tidy): array-to-pointer decay
            telemetry::warning(
                "SocketLib",
                "Socket `{}` handshake failed: SSL_get_error={} detail={}",
                m_socket,
                err,
                err_buf
            );
            telemetry::otel.event(
                "socket.tls.handshake_failed",
                {{"fd", std::to_string(m_socket)},
                 {"ssl_error", std::to_string(err)},
                 {"detail", std::string{err_buf}}}
            );
            return {VALUES::ERRORED};
        } else {
            telemetry::otel.event("socket.handshake_plain_tcp", {{"fd", std::to_string(m_socket)}});
            telemetry::fatal(
                "SocketLib",
                "Socket `{}` is a plain TCP socket, no handshake needed",
                m_socket
            );
        }
    }

    /**
     * @brief Drives the handshake, re-arming while it would block.
     * @param callback called once with the final status.
     * @param iflags forwarded to the leverager.
     * @warning TLS/QUIC only; other protocols terminate the process.
     */
    void async_handshake(
        std::move_only_function<void(SocketStatus)> callback,
        std::uint8_t iflags = 0
    ) noexcept
    {
        if constexpr (Protocol == Protocol::TLS || Protocol == Protocol::QUIC) {
            if (m_leverager) {
                auto attempt = std::make_shared<std::function<void(int)>>();
                *attempt = [this,
                            callback = std::move(callback),
                            iflags,
                            attempt](int res, std::uint32_t) mutable
                {
                    // The re-arm itself failed — no point driving the handshake further.
                    if (res < 0) {
                        telemetry::warning(
                            "SocketLib",
                            "socket {} async handshake failed err={}",
                            m_socket,
                            res
                        );
                        telemetry::otel.event(
                            "socket.tls.async_handshake_failed",
                            {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(res)}}
                        );
                        callback(SocketStatus(VALUES::ERRORED));
                        return;
                    }

                    // Push the handshake state machine forward one step synchronously.
                    bool wait_for_write = false;
                    SocketStatus status = sync_handshake(&wait_for_write);

                    // Still not done — re-arm on whichever direction sync_handshake() said it's
                    // waiting on (zero-length recv/send just re-triggers the leverager on that fd).
                    if (status.would_have_blocked()) {
                        if (wait_for_write) {
                            m_leverager->get().send(m_socket, nullptr, 0, 0, *attempt, iflags);
                        } else {
                            m_leverager->get().recv(m_socket, nullptr, 0, 0, *attempt, iflags);
                        }
                    }

                    callback(status);
                };

                // Call to jumpstart the async handshake process, it will immediately call the
                // callback which will then re-arm itself until the handshake is complete or fails
                (*attempt)(0);
            } else {
                telemetry::otel.event("socket.leverager_not_set", {{"site", "async_handshake"}});
                telemetry::fatal(
                    "SocketLib",
                    "m_leverager is not set so async funtion calls cannot be used"
                );
            }
        } else {
            telemetry::otel.event(
                "socket.handshake_plain_tcp",
                {{"fd", std::to_string(m_socket)}, {"site", "async_handshake"}}
            );
            telemetry::fatal(
                "SocketLib",
                "Socket `{}` is a plain TCP socket, no handshake needed",
                m_socket
            );
        }
    }

    /**
     * @brief Reports whether the handshake finished.
     * @warning The condition checks TCP instead of TLS, so TCP reads false and TLS reads true.
     * @return the (currently wrong) handshake state.
     */
    [[nodiscard]] bool is_handshake_done() const noexcept
    {
        // See the @warning above — this condition is likely supposed to read `TLS || QUIC`.
        if constexpr (Protocol == Protocol::TCP || Protocol == Protocol::QUIC) {
            return (m_ssl != nullptr) && (SSL_is_init_finished(m_ssl) != 0);
        }
        return true;
    }

    /**
     * @brief Blocks on an accept and wraps the client.
     * @warning Accepted sockets get no leverager, so `async_*` calls on them terminate.
     * @return a live client socket, or an invalid one when the accept would block.
     */
    [[nodiscard]] Socket<Protocol> sync_accept() const
    {
        if constexpr (Protocol == Protocol::TCP || Protocol == Protocol::TLS) {
            sockaddr_storage client_addr{};
            socklen_t addr_len = sizeof(client_addr);

            // Would-block/interrupted isn't a real failure — just hand back an invalid Socket
            // so the caller knows to try again later.
            SOCKET client_fd = ::accept(
                m_socket,
                reinterpret_cast<sockaddr*>(&client_addr),
                &addr_len
            ); // FIXME(clang-tidy): reinterpret_cast usage
            if (client_fd == INVALID_SOCKET) {
                const auto ERR = get_error_code();

                if (ERR == EWOULDBLOCK || ERR == EAGAIN || ERR == EINTR) {
                    // Normal steady state for a non-blocking accept poll — no log, this fires on
                    // every scheduler pass.
                    return Socket<Protocol>{};
                }

                telemetry::error(
                    "SocketLib",
                    "Critical failure in accept() syscall with error code `{}`",
                    ERR
                );
                telemetry::otel.event(
                    "socket.accept.failed",
                    {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(ERR)}}
                );
            }

            // TLS: wrap the freshly-accepted fd in its own SSL object, in server (accept) mode,
            // before handing it back as a Socket.
            if constexpr (Protocol == Protocol::TLS) {
                SSL* client_ssl = SSL_new(m_ssl_ctx);
                if (client_ssl == nullptr) {
                    closesocket(client_fd);
                    telemetry::error(
                        "SocketLib",
                        "Failed to create SSL object for accepted connection"
                    );
                    telemetry::otel.event(
                        "socket.tls.create_ssl_object_failed",
                        {{"site", "sync_accept"}}
                    );
                }

                if (SSL_set_fd(client_ssl, client_fd) == 0) {
                    SSL_free(client_ssl);
                    closesocket(client_fd);
                    telemetry::error(
                        "SocketLib",
                        "Failed to associate SSL object with accepted socket"
                    );
                    telemetry::otel.event("socket.tls.set_fd_failed", {{"site", "sync_accept"}});
                }

                SSL_set_accept_state(client_ssl);

                auto endpoint = Endpoint(
                    reinterpret_cast<sockaddr*>(&client_addr)
                ); // FIXME(clang-tidy): reinterpret_cast usage
                telemetry::debug(
                    "SocketLib",
                    "socket {} accepted new TLS connection from {}:{}",
                    m_socket,
                    endpoint.get_address(),
                    endpoint.get_port()
                );

                return Socket<Protocol>{client_fd, client_ssl, std::move(endpoint)};
            }

            // Plain TCP: just wrap the fd, no SSL object needed.
            auto endpoint = Endpoint(
                reinterpret_cast<sockaddr*>(&client_addr)
            ); // FIXME(clang-tidy): reinterpret_cast usage
            telemetry::debug(
                "SocketLib",
                "socket {} accepted new TCP connection from {}:{}",
                m_socket,
                endpoint.get_address(),
                endpoint.get_port()
            );

            return Socket<Protocol>{client_fd, std::move(endpoint)};
        } else if constexpr (Protocol == Protocol::QUIC) {
            // QUIC connections aren't accepted off a listening fd the BSD-socket way — they're
            // pulled off the shared UDP socket's SSL object as individual QUIC streams/conns.
            if (m_ssl == nullptr) {
                telemetry::error(
                    "SocketLib",
                    "Socket `{}` SSL object is not initialized for QUIC accept",
                    m_socket
                );
                telemetry::otel.event(
                    "socket.tls.ssl_not_initialized",
                    {{"fd", std::to_string(m_socket)}, {"site", "sync_accept_quic"}}
                );
            }

            SSL* client_ssl = SSL_accept_connection(m_ssl, 0);
            if (client_ssl == nullptr) {
                telemetry::error(
                    "SocketLib",
                    "Socket `{}` failed to accept new QUIC connection ",
                    m_socket
                );
                telemetry::otel.event(
                    "socket.quic.accept_failed",
                    {{"fd", std::to_string(m_socket)}}
                );
            }

            telemetry::debug("SocketLib", "socket {} accepted new QUIC connection", m_socket);
            return Socket<Protocol>{m_socket, client_ssl};

        } else {
            telemetry::otel.event("socket.accept_unsupported_protocol", {{"site", "sync_accept"}});
            telemetry::fatal(
                "SocketLib",
                "Accept is only supported for TCP, TLS and QUIC protocols"
            );
        }
    }

    /**
     * @brief Queues an accept and hands the client back.
     * @param callback invoked with the accepted socket.
     * @param iflags forwarded to the leverager.
     * @warning The QUIC branch returns a value from a `void` function, so it cannot compile.
     */
    // bugprone-exception-escape: not `noexcept` (see below) — this method isn't a virtual
    // override and doesn't satisfy any AsyncSendable/AsyncReceivable/AsyncClose-style concept in
    // interfaces::io (grepped — async_accept isn't referenced there at all), so there's no
    // contract requiring it to stay noexcept. Dropping the qualifier is the genuine fix: the
    // std::make_shared allocations and the leverager's accept() call can legitimately throw
    // (bad_alloc, submission-time failures), and letting that propagate to the caller is more
    // honest than pretending it can't.
    // readability-function-cognitive-complexity: genuinely fixed, not NOLINT'd — the
    // would-block-vs-critical-failure classification is now report_async_accept_failure(), and
    // the TLS SSL-object setup is now create_accepted_tls_ssl(), both private methods below.
    void async_accept(
        std::move_only_function<void(Socket<Protocol>)> callback,
        std::uint8_t iflags = 0
    )
    {
        if constexpr (Protocol == Protocol::TCP || Protocol == Protocol::TLS) {
            if (m_leverager) {
                auto client_addr = std::make_shared<sockaddr_storage>();
                auto addr_len = std::make_shared<socklen_t>(sizeof(sockaddr_storage));

                m_leverager->get().accept(
                    m_socket,
                    reinterpret_cast<sockaddr*>(client_addr.get()),
                    addr_len.get(),
                    0, // FIXME(clang-tidy): reinterpret_cast usage
                    [this,
                     client_addr,
                     addr_len,
                     callback = std::move(callback)](int res, std::uint32_t) mutable
                    {
                        // Same would-block-vs-real-failure split as sync_accept(), just routed
                        // through the callback instead of a direct return.
                        if (report_async_accept_failure(res, callback)) {
                            return;
                        }

                        auto client_fd = static_cast<SOCKET>(res);

                        // TLS: wrap the fd in a fresh SSL object same as sync_accept(), but
                        // thread m_leverager through so the accepted Socket can do async I/O too.
                        if constexpr (Protocol == Protocol::TLS) {
                            SSL* client_ssl = create_accepted_tls_ssl(client_fd);
                            if (client_ssl == nullptr) {
                                callback(Socket<Protocol>{});
                                return;
                            }

                            auto endpoint = Endpoint(
                                reinterpret_cast<sockaddr*>(client_addr.get())
                            ); // FIXME(clang-tidy): reinterpret_cast usage
                            telemetry::debug(
                                "SocketLib",
                                "socket {} accepted new TLS connection from {}:{}",
                                m_socket,
                                endpoint.get_address(),
                                endpoint.get_port()
                            );
                            callback(
                                Socket<Protocol>{
                                    client_fd,
                                    client_ssl,
                                    std::move(endpoint),
                                    m_leverager
                                }
                            );
                            return;
                        }
                        // Plain TCP: wrap the fd, still threading m_leverager through.
                        auto endpoint = Endpoint(
                            reinterpret_cast<sockaddr*>(client_addr.get())
                        ); // FIXME(clang-tidy): reinterpret_cast usage
                        telemetry::debug(
                            "SocketLib",
                            "socket {} accepted new TCP connection from {}:{}",
                            m_socket,
                            endpoint.get_address(),
                            endpoint.get_port()
                        );

                        callback(Socket<Protocol>{client_fd, std::move(endpoint), m_leverager});
                    },
                    iflags
                );
            } else {
                telemetry::otel.event("socket.leverager_not_set", {{"site", "async_accept"}});
                telemetry::fatal(
                    "SocketLib",
                    "m_leverager is not set so async funtion calls cannot be used"
                );
            }
        } else if constexpr (Protocol == Protocol::QUIC) {
            if (m_ssl == nullptr) {
                telemetry::error(
                    "SocketLib",
                    "Socket `{}` SSL object is not initialized for QUIC accept",
                    m_socket
                );
                telemetry::otel.event(
                    "socket.tls.ssl_not_initialized",
                    {{"fd", std::to_string(m_socket)}, {"site", "async_accept_quic"}}
                );
            }

            SSL* client_ssl = SSL_accept_connection(m_ssl, 0);
            if (client_ssl == nullptr) {
                telemetry::error(
                    "SocketLib",
                    "Socket `{}` failed to accept new QUIC connection ",
                    m_socket
                );
                telemetry::otel.event(
                    "socket.quic.accept_failed",
                    {{"fd", std::to_string(m_socket)}}
                );
            }

            telemetry::debug("SocketLib", "socket {} accepted new QUIC connection", m_socket);
            return Socket<Protocol>{m_socket, client_ssl};

        } else {
            telemetry::otel.event("socket.accept_unsupported_protocol", {{"site", "async_accept"}});
            telemetry::fatal(
                "SocketLib",
                "Accept is only supported for TCP, TLS and QUIC protocols"
            );
        }
    }

    /**
     * @brief Sends bytes, blocking.
     * @param buffer caller-owned bytes, read during the call.
     * @param length bytes to send.
     * @param addr UDP-only destination, null for the connected endpoint.
     * @return bytes sent and a status; bytes are 0 unless VALID.
     */
    // readability-function-cognitive-complexity: genuinely fixed, not NOLINT'd — the SSL-error
    // mapping switch (want-read/want-write/zero-return/syscall/default) is now
    // map_send_ssl_error(), a private method below, pulled out purely to bring this function's
    // complexity down; logic and ordering are unchanged.
    std::pair<std::size_t, SocketStatus>
    sync_send(const std::byte* buffer, const std::size_t LENGTH, AddressInfo* addr = nullptr) const
    {
        std::size_t sent_bytes{0};
        int ssl_call_result{0};

        std::unique_lock<std::mutex> ssl_lock{m_ssl_mutex, std::defer_lock};
        if constexpr (Protocol == Protocol::TLS || Protocol == Protocol::QUIC) {
            ssl_lock.lock();
        }

        // Dispatch the actual write per-protocol — plain send() for TCP/UDP, SSL_write_ex for
        // TLS/QUIC unless kTLS has taken over the record layer (then it's a plain send() too).
        if constexpr (Protocol == Protocol::TCP) {
            sent_bytes = ::send(
                m_socket,
                reinterpret_cast<const char*>(buffer), // FIXME(clang-tidy): reinterpret_cast usage
                static_cast<buffsize_t>(LENGTH),
                0
            );
        } else if constexpr (Protocol == Protocol::TLS) {
            if (m_ktls_tx) {
                sent_bytes = ::send(
                    m_socket,
                    reinterpret_cast<const char*>(
                        buffer
                    ), // FIXME(clang-tidy): reinterpret_cast usage
                    static_cast<buffsize_t>(LENGTH),
                    0
                );
            } else {
                ssl_call_result = SSL_write_ex(
                    m_ssl,
                    reinterpret_cast<const void*>(
                        buffer
                    ), // FIXME(clang-tidy): reinterpret_cast usage
                    LENGTH,
                    &sent_bytes
                );
            }
        } else if constexpr (Protocol == Protocol::QUIC) {
            ssl_call_result = SSL_write_ex(
                m_ssl,
                reinterpret_cast<const void*>(buffer),
                LENGTH,
                &sent_bytes
            ); // FIXME(clang-tidy): reinterpret_cast usage
        } else if constexpr (Protocol == Protocol::UDP) {
            if (addr != nullptr) {
                sent_bytes = ::sendto(
                    m_socket,
                    reinterpret_cast<const char*>(
                        buffer
                    ), // FIXME(clang-tidy): reinterpret_cast usage
                    static_cast<buffsize_t>(LENGTH),
                    0,
                    reinterpret_cast<const sockaddr*>(
                        &addr->get_data()
                    ), // FIXME(clang-tidy): reinterpret_cast usage
                    addr->get_size()
                );
            } else {
                sent_bytes = ::sendto(
                    m_socket,
                    reinterpret_cast<const char*>(
                        buffer
                    ), // FIXME(clang-tidy): reinterpret_cast usage
                    static_cast<buffsize_t>(LENGTH),
                    0,
                    static_cast<sockaddr*>(m_socket_address_info->ai_addr),
                    m_socket_address_info->ai_addrlen
                );
            }
        }

        // kTLS bypasses SSL_write_ex entirely (it's a plain send() above), so its error handling
        // lives in the `else` below — this branch only covers the non-kTLS SSL_write_ex path.
        if (!m_ktls_tx) {
            if constexpr (Protocol == Protocol::TLS || Protocol == Protocol::QUIC) {
                if (ssl_call_result <= 0) {
                    return map_send_ssl_error(ssl_call_result);
                }
            }
        } else {
            // Plain send()/sendto() path (TCP, UDP, or kTLS-offloaded TLS) — same
            // would-block-vs-real-error split as everywhere else in this class.
            if (sent_bytes < 0) {
                const auto ERR = get_error_code();
                if (ERR == EWOULDBLOCK) {
                    telemetry::warning(
                        "SocketLib",
                        "Send on socket `{}` would have blocked, no buffer space available",
                        m_socket
                    );
                    telemetry::otel.event(
                        "socket.send.would_block",
                        {{"fd", std::to_string(m_socket)}}
                    );
                    return std::make_pair(0, SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
                }
                telemetry::warning(
                    "SocketLib",
                    "Socket `{}` critical failure in send() syscall",
                    m_socket
                );
                telemetry::otel.event(
                    "socket.send.critical_failure",
                    {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(ERR)}}
                );
                return std::make_pair(0, SocketStatus(VALUES::ERRORED, ERR));
            }
        }

        telemetry::debug("SocketLib", "socket {} sent {} bytes", m_socket, sent_bytes);
        return std::make_pair(sent_bytes, SocketStatus(VALUES::VALID));
    }

    /**
     * @brief Sends bytes asynchronously through the leverager.
     * @param buffer caller-owned until `callback` fires.
     * @param length bytes to send.
     * @param callback invoked with bytes sent and status.
     * @param addr UDP-only destination, null for the connected endpoint.
     * @param iflags forwarded to the leverager.
     * @warning Non-kTLS TLS and a missing leverager both terminate the process.
     */
    // bugprone-exception-escape: genuinely fixed, not NOLINT'd — the whole body below is wrapped
    // in a top-level try/catch so nothing can escape this noexcept function. It has to stay
    // noexcept: interfaces::io::AsyncSendable's requires-expression demands
    // `{ sock.async_send(...) } noexcept -> std::same_as<void>`, and
    // io/base/engine/flow/sender/async.cppm has `static_assert(AsyncSendable<Socket<TCP>,
    // SocketStatus>)`, which would stop compiling if this lost noexcept. What can actually throw
    // here: std::make_shared (QUIC branch), converting the completion lambdas to the leverager's
    // `completion_callback`/`std::function` (the type-erasing conversion can allocate), and the
    // leverager's own send()/sendmsg() calls (they queue through Context::submit_async(), which
    // isn't noexcept). If any of that throws, `callback` may already be moved-from (empty) by the
    // time we reach the catch — `if (callback)` on a move_only_function is a safe, well-defined
    // check for that, so we only re-invoke it when it's still ours to call, and that
    // re-invocation is itself guarded so a throwing callback can't escape either.
    // readability-function-cognitive-complexity: genuinely fixed, not NOLINT'd — the three
    // TCP/TLS + UDP(addr) + UDP(no-addr) completion lambdas were byte-identical, so they're now
    // one shared complete_async_send() helper; the QUIC retry loop's SSL-error switch is now
    // handle_async_send_ssl_wait(). Both are private methods below, called instead of inlined.
    void async_send(
        const std::byte* buffer,
        const std::size_t LENGTH,
        std::move_only_function<void(std::size_t, SocketStatus)> callback,
        AddressInfo* addr = nullptr,
        std::uint8_t iflags = 0
    ) noexcept
    {
        try {
            if (m_leverager) {
                if constexpr (Protocol == Protocol::TCP || Protocol == Protocol::TLS) {
                    // Non-kTLS TLS can't do async send — SSL_write_ex's return semantics don't map
                    // onto a single completion, so refuse instead of behaving weirdly.
                    if constexpr (Protocol == Protocol::TLS) {
                        if (!m_ktls_tx) {
                            telemetry::otel.event(
                                "socket.async_send.tls_without_ktls_unsupported",
                                {{"fd", std::to_string(m_socket)}}
                            );
                            telemetry::fatal(
                                "SocketLib",
                                "Async send is not supported for TLS sockets without kTLS enabled "
                                "due "
                                "to "
                                "the complexity of handling SSL_write's various return conditions "
                                "in "
                                "an "
                                "async context. Please enable kTLS for this socket to use async "
                                "send."
                            );
                        }
                    }
                    m_leverager->get().send(
                        m_socket,
                        buffer,
                        static_cast<unsigned>(LENGTH),
                        0,
                        [this,
                         callback = std::move(callback)](int sent_bytes, std::uint32_t) mutable
                        {
                            complete_async_send(sent_bytes, callback);
                        },
                        iflags
                    );
                } else if constexpr (Protocol == Protocol::UDP) {
                    // Explicit destination given vs falling back to this socket's own resolved
                    // endpoint — same sendmsg() plumbing either way, just a different msg_name;
                    // these two cases used to be fully duplicated blocks (down to the completion
                    // lambda), merged here into one shared iovec/msghdr/sendmsg call since only
                    // the two msg_name/msg_namelen assignments actually differed.
                    iovec iov{};
                    iov.iov_base = const_cast<std::byte*>(
                        buffer
                    ); // NOLINT(cppcoreguidelines-pro-type-const-cast) — iovec::iov_base is a plain
                       // (non-const) void* by POSIX definition; sendmsg() only reads it here, but
                       // the struct's field type forces the const_cast
                    iov.iov_len = LENGTH;

                    msghdr msg{};
                    if (addr != nullptr) {
                        msg.msg_name = reinterpret_cast<sockaddr*>(
                            &addr->get_data()
                        ); // FIXME(clang-tidy): reinterpret_cast usage
                        msg.msg_namelen = addr->get_size();
                    } else {
                        msg.msg_name = static_cast<sockaddr*>(m_socket_address_info->ai_addr);
                        msg.msg_namelen = m_socket_address_info->ai_addrlen;
                    }
                    msg.msg_iov = &iov;
                    msg.msg_iovlen = 1;

                    m_leverager->get().sendmsg(
                        m_socket,
                        &msg,
                        0,
                        [this,
                         callback = std::move(callback)](int sent_bytes, std::uint32_t) mutable
                        {
                            complete_async_send(sent_bytes, callback);
                        },
                        iflags
                    );
                } else if constexpr (Protocol == Protocol::QUIC) {
                    auto attempt = std::make_shared<std::function<void(int)>>();
                    *attempt = [this,
                                buffer,
                                LENGTH,
                                callback = std::move(callback),
                                iflags,
                                attempt](int res, std::uint32_t) mutable
                    {
                        attempt_async_quic_send(res, buffer, LENGTH, attempt, callback, iflags);
                    };

                    // Call to jumpstart the async send process
                    (*attempt)(0);
                } else {
                    telemetry::otel.event("socket.async_send.unsupported_protocol");
                    telemetry::fatal("SocketLib", "Unsupported protocol for async send");
                }
            } else {
                telemetry::otel.event("socket.leverager_not_set", {{"site", "async_send"}});
                telemetry::fatal(
                    "SocketLib",
                    "m_leverager is not set so async funtion calls cannot be used"
                );
            }
        } catch (...) {
            // The actual diagnostic-logging/callback-recovery logic lives in
            // report_async_io_exception() below, kept as a separate method (rather than inlined
            // here) specifically so its own try/catch nesting doesn't count against this
            // function's cognitive complexity too.
            report_async_io_exception("async_send", callback);
        }
    }

    /**
     * @brief Receives into an iterator, starting at an offset.
     * @tparam Out output iterator over `std::byte`.
     * @param out destination advanced by `start_offset`.
     * @param length logical buffer length.
     * @param start_offset where this call's data lands.
     * @param addr UDP-only sender out-param.
     * @warning `start_offset > length` wraps unsigned and defeats the bounds check.
     * @return bytes received and a status.
     */
    // readability-function-cognitive-complexity: genuinely fixed, not NOLINT'd — the SSL-error
    // mapping switch is now map_receive_ssl_error(), a private method below shared with the other
    // sync_receive() overload (the two switches were byte-identical); logic and ordering are
    // unchanged.
    template<std::output_iterator<std::byte> Out>
    std::pair<std::size_t, SocketStatus> sync_receive(
        Out out,
        const std::size_t LENGTH,
        const std::size_t START_OFFSET = 0,
        AddressInfo* addr = nullptr
    )
    {
        // Advance the destination iterator past the part of the buffer we're not filling this
        // call, then figure out how much room is actually left for the read.
        std::advance(out, START_OFFSET);
        const auto MAX_LENGTH = LENGTH - START_OFFSET;

        std::unique_lock<std::mutex> ssl_lock{m_ssl_mutex, std::defer_lock};
        if constexpr (Protocol == Protocol::TLS || Protocol == Protocol::QUIC) {
            ssl_lock.lock();
        }

        if (MAX_LENGTH < 0) {
            telemetry::error(
                "SocketLib",
                "Start offset {} is greater than the total buffer length {}",
                START_OFFSET,
                LENGTH
            );
            telemetry::otel.event(
                "socket.receive.invalid_offset",
                {{"start_offset", std::to_string(START_OFFSET)}, {"length", std::to_string(LENGTH)}}
            );
            return std::make_pair(0, SocketStatus(VALUES::ERRORED));
        }

        std::size_t received_bytes{0};
        int ssl_call_result{0};

        // Dispatch the actual read per-protocol, mirroring sync_send()'s dispatch shape.
        if constexpr (Protocol == Protocol::TCP) {
            received_bytes = ::recv(
                m_socket,
                reinterpret_cast<char*>(
                    std::to_address(out)
                ), // FIXME(clang-tidy): reinterpret_cast usage
                static_cast<buffsize_t>(MAX_LENGTH),
                0
            );
        } else if constexpr (Protocol == Protocol::TLS) {
            if (m_ktls_rx) {
                received_bytes = ::recv(
                    m_socket,
                    reinterpret_cast<char*>(
                        std::to_address(out)
                    ), // FIXME(clang-tidy): reinterpret_cast usage
                    static_cast<buffsize_t>(MAX_LENGTH),
                    0
                );
            } else {
                ssl_call_result = SSL_read_ex(
                    m_ssl,
                    reinterpret_cast<void*>(
                        std::to_address(out)
                    ), // FIXME(clang-tidy): reinterpret_cast usage
                    MAX_LENGTH,
                    &received_bytes
                );
            }
        } else if constexpr (Protocol == Protocol::QUIC) {
            ssl_call_result = SSL_read_ex(
                m_ssl,
                reinterpret_cast<void*>(
                    std::to_address(out)
                ), // FIXME(clang-tidy): reinterpret_cast usage
                MAX_LENGTH,
                &received_bytes
            );
        } else if constexpr (Protocol == Protocol::UDP) {
            m_socket_input_buffer_length = sizeof(m_socket_input_buffer);

            received_bytes = ::recvfrom(
                m_socket,
                reinterpret_cast<char*>(
                    std::to_address(out)
                ), // FIXME(clang-tidy): reinterpret_cast usage
                static_cast<buffsize_t>(MAX_LENGTH),
                0,
                reinterpret_cast<sockaddr*>(
                    &m_socket_input_buffer
                ), // FIXME(clang-tidy): reinterpret_cast usage
                &m_socket_input_buffer_length
            );
            if (addr) {
                addr->set(m_socket_input_buffer, m_socket_input_buffer_length);
            }
        }

        // kTLS bypasses SSL_read_ex (it's a plain recv() above), so its error handling lives in
        // the `else` below — this branch only covers the non-kTLS SSL_read_ex path.
        if (!m_ktls_rx) {
            if constexpr (Protocol == Protocol::TLS || Protocol == Protocol::QUIC) {
                if (ssl_call_result <= 0) {
                    return map_receive_ssl_error(ssl_call_result);
                }
            }
        } else {
            // Plain recv()/recvfrom() path (TCP, UDP, or kTLS-offloaded TLS) — a 0-byte read
            // here genuinely means the peer closed, not "nothing arrived yet".
            if (received_bytes < 0) {
                const auto ERR = get_error_code();
                if (ERR == EWOULDBLOCK || ERR == EAGAIN) {
                    telemetry::warning(
                        "SocketLib",
                        "Receive on socket `{}` would have blocked, no data available",
                        m_socket
                    );
                    telemetry::otel.event(
                        "socket.receive.would_block",
                        {{"fd", std::to_string(m_socket)}}
                    );
                    return std::make_pair(0, SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
                }
                telemetry::warning(
                    "SocketLib",
                    "Socket `{}` critical failure in recv() syscall",
                    m_socket
                );
                telemetry::otel.event(
                    "socket.receive.critical_failure",
                    {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(ERR)}}
                );
                return std::make_pair(0, SocketStatus(VALUES::ERRORED, ERR));
            }

            telemetry::debug("SocketLib", "socket {} cleanly disconnected", m_socket);
            return std::make_pair(0, SocketStatus(VALUES::CLEANLY_DISCONNECTED));
        }

        telemetry::debug("SocketLib", "socket {} received {} bytes", m_socket, received_bytes);
        return std::make_pair(received_bytes, SocketStatus(VALUES::VALID));
    }

    /**
     * @brief Receives with a whole-message or as-arrived wait mode.
     * @tparam Out output iterator over `std::byte`.
     * @param out destination iterator.
     * @param length max bytes to receive.
     * @param wait `MSG_WAITALL` semantics, or return on first data.
     * @param addr UDP-only sender out-param.
     * @warning Windows toggles persistent non-blocking state, so concurrent use races.
     * @return bytes received and a status.
     */
    // readability-function-cognitive-complexity: genuinely fixed, not NOLINT'd — the wait-mode
    // flag setup (MSG_WAITALL vs MSG_DONTWAIT/set_non_blocking) was the same shape 3 times over
    // (TCP, TLS-with-kTLS, UDP), now shared via prepare_receive_wait_flags(); the SSL-error
    // mapping switch is now map_receive_ssl_error(), the same private method the other
    // sync_receive() overload uses (the two switches were byte-identical). Logic and ordering are
    // unchanged; the post-call Windows-only `set_non_blocking(false)` restore stays inline per
    // branch since UDP's original code never had that restore step (an existing TCP/TLS-vs-UDP
    // asymmetry, not something this pass should silently "fix").
    template<std::output_iterator<std::byte> Out>
    std::pair<std::size_t, SocketStatus> sync_receive(
        Out out,
        const std::size_t LENGTH,
        WaitMode wait = WaitMode::AS_SOON_AS_ARRIVED,
        AddressInfo* addr = nullptr
    )
    {
        std::size_t received_bytes{0};
        int ssl_call_result{0};

        std::unique_lock<std::mutex> ssl_lock{m_ssl_mutex, std::defer_lock};
        if constexpr (Protocol == Protocol::TLS || Protocol == Protocol::QUIC) {
            ssl_lock.lock();
        }

        // Plain TCP: MSG_WAITALL blocks until `length` bytes show up; otherwise grab whatever's
        // there right now. Non-Windows does that per-call via MSG_DONTWAIT; Windows has no
        // per-call non-blocking flag on recv() so it has to flip the socket's mode around the
        // call instead (see the class-level @warning about that being a real race).
        if constexpr (Protocol == Protocol::TCP) {
            int flags = prepare_receive_wait_flags(wait, MSG_WAITALL);

            received_bytes = ::recv(
                m_socket,
                reinterpret_cast<char*>(
                    std::to_address(out)
                ), // FIXME(clang-tidy): reinterpret_cast usage
                static_cast<buffsize_t>(LENGTH),
                flags
            );

            if constexpr (IS_WINDOWS) {
                set_non_blocking(false);
            }
        } else if constexpr (Protocol == Protocol::TLS) {
            // kTLS active: same MSG_WAITALL/MSG_DONTWAIT dance as plain TCP above, since the
            // kernel's doing the record layer.
            if (m_ktls_rx) {
                int flags = prepare_receive_wait_flags(wait, MSG_WAITALL);

                received_bytes = ::recv(
                    m_socket,
                    reinterpret_cast<char*>(
                        std::to_address(out)
                    ), // FIXME(clang-tidy): reinterpret_cast usage
                    static_cast<buffsize_t>(LENGTH),
                    flags
                );

                if constexpr (IS_WINDOWS) {
                    set_non_blocking(false);
                }
            } else {
                // No kTLS: toggle SSL's partial-write mode around a non-waiting read so
                // SSL_read_ex can hand back less than `length` instead of insisting on a full
                // fill, then restore the mode afterward.
                ssl_call_result = read_ssl_with_partial_mode_toggle(
                    wait,
                    reinterpret_cast<void*>(std::to_address(out)),
                    LENGTH,
                    received_bytes
                ); // FIXME(clang-tidy): reinterpret_cast usage
            }

        } else if constexpr (Protocol == Protocol::QUIC) {
            // Same partial-write-mode toggle as non-kTLS TLS above.
            ssl_call_result = read_ssl_with_partial_mode_toggle(
                wait,
                reinterpret_cast<void*>(std::to_address(out)),
                LENGTH,
                received_bytes
            ); // FIXME(clang-tidy): reinterpret_cast usage
        } else if constexpr (Protocol == Protocol::UDP) {
            m_socket_input_buffer_length = sizeof(m_socket_input_buffer);

            // UDP has no MSG_WAITALL equivalent — WAIT_FOR_WHOLE_MESSAGE here just means
            // "block until a datagram arrives" (the default), AS_SOON_AS_ARRIVED goes
            // non-blocking. Passing 0 as the "waiting" flag means prepare_receive_wait_flags()
            // never sets MSG_WAITALL, matching the original UDP-only behavior exactly.
            int flags = prepare_receive_wait_flags(wait, 0);

            received_bytes = ::recvfrom(
                m_socket,
                reinterpret_cast<char*>(
                    std::to_address(out)
                ), // FIXME(clang-tidy): reinterpret_cast usage
                static_cast<buffsize_t>(LENGTH),
                flags,
                reinterpret_cast<sockaddr*>(
                    &m_socket_input_buffer
                ), // FIXME(clang-tidy): reinterpret_cast usage
                &m_socket_input_buffer_length
            );
            if (addr) {
                addr->set(m_socket_input_buffer, m_socket_input_buffer_length);
            }
        }

        // Same non-kTLS-SSL-error-vs-plain-syscall-error split as the offset overload above.
        if (!m_ktls_rx) {
            if constexpr (Protocol == Protocol::TLS || Protocol == Protocol::QUIC) {
                if (ssl_call_result <= 0) {
                    return map_receive_ssl_error(ssl_call_result);
                }
            }
        } else {
            if (received_bytes < 0) {
                const auto ERR = get_error_code();
                if (ERR == EWOULDBLOCK || ERR == EAGAIN) {
                    telemetry::warning(
                        "SocketLib",
                        "Receive on socket `{}` would have blocked, no data available",
                        m_socket
                    );
                    telemetry::otel.event(
                        "socket.receive.would_block",
                        {{"fd", std::to_string(m_socket)}}
                    );
                    return std::make_pair(0, SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
                }
                telemetry::warning(
                    "SocketLib",
                    "Socket `{}` critical failure in recv() syscall",
                    m_socket
                );
                telemetry::otel.event(
                    "socket.receive.critical_failure",
                    {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(ERR)}}
                );
                return std::make_pair(0, SocketStatus(VALUES::ERRORED, ERR));
            }
            telemetry::debug("SocketLib", "socket {} cleanly disconnected", m_socket);
            return std::make_pair(0, SocketStatus(VALUES::CLEANLY_DISCONNECTED));
        }

        telemetry::debug("SocketLib", "socket {} received {} bytes", m_socket, received_bytes);
        return std::make_pair(received_bytes, SocketStatus(VALUES::VALID));
    }

    /**
     * @brief Receives asynchronously through the leverager.
     * @tparam Out output iterator over `std::byte`.
     * @param out caller-owned destination until `callback` fires.
     * @param length max bytes to receive.
     * @param callback invoked with bytes received and status.
     * @param iflags forwarded to the leverager.
     * @warning Non-kTLS TLS and a missing leverager both terminate the process.
     */
    // bugprone-exception-escape: genuinely fixed, not NOLINT'd — same reasoning and pattern as
    // async_send() above: the whole body is wrapped in a top-level try/catch, funneling into the
    // shared report_async_io_exception() helper on any exception, so nothing can escape. Stays
    // noexcept because interfaces::io::AsyncReceivable's requires-expression demands
    // `{ sock.async_receive(...) } noexcept -> std::same_as<void>`.
    // readability-function-cognitive-complexity: genuinely fixed, not NOLINT'd — the TCP/TLS and
    // UDP completion lambdas were byte-identical, so they're now one shared
    // complete_async_receive() helper; the QUIC retry loop's attempt lambda and its SSL-error
    // switch are now attempt_async_quic_receive() and handle_async_receive_ssl_wait(), mirroring
    // async_send()'s decomposition.
    template<std::output_iterator<std::byte> Out>
    void async_receive(
        Out out,
        const std::size_t LENGTH,
        std::move_only_function<void(std::size_t, SocketStatus)> callback,
        std::uint8_t iflags = 0
    ) noexcept
    {
        try {
            if (m_leverager) {
                if constexpr (Protocol == Protocol::TCP || Protocol == Protocol::TLS) {
                    // Same non-kTLS-TLS refusal as async_send() — no clean way to map SSL_read_ex
                    // onto a single async completion without kernel offload.
                    if constexpr (Protocol == Protocol::TLS) {
                        if (!m_ktls_rx) {
                            telemetry::otel.event(
                                "socket.async_receive.tls_without_ktls_unsupported",
                                {{"fd", std::to_string(m_socket)}}
                            );
                            telemetry::fatal(
                                "SocketLib",
                                "Async receive is not supported for TLS "
                                "sockets without kTLS enabled due to "
                                "the complexity of handling SSL_write's "
                                "various return conditions in an "
                                "async context. Please enable kTLS for "
                                "this socket to use async receive."
                            );
                        }
                    }
                    m_leverager->get().recv(
                        m_socket,
                        reinterpret_cast<char*>(
                            std::to_address(out)
                        ), // FIXME(clang-tidy): reinterpret_cast usage
                        static_cast<unsigned>(LENGTH),
                        0,
                        [this,
                         callback = std::move(callback)](int received_bytes, std::uint32_t) mutable
                        {
                            complete_async_receive(received_bytes, callback);
                        },
                        iflags
                    );
                } else if constexpr (Protocol == Protocol::UDP) {
                    iovec iov{};
                    iov.iov_base = reinterpret_cast<char*>(
                        std::to_address(out)
                    ); // FIXME(clang-tidy): reinterpret_cast usage
                    iov.iov_len = LENGTH;

                    msghdr msg{};
                    msg.msg_iov = &iov;
                    msg.msg_iovlen = 1;
                    msg.msg_name = &m_socket_input_buffer;
                    msg.msg_namelen = sizeof(m_socket_input_buffer);

                    m_leverager->get().recvmsg(
                        m_socket,
                        &msg,
                        0,
                        [this,
                         callback = std::move(callback)](int received_bytes, std::uint32_t) mutable
                        {
                            complete_async_receive(received_bytes, callback);
                        },
                        iflags
                    );
                } else if constexpr (Protocol == Protocol::QUIC) {
                    auto* data_ptr = reinterpret_cast<char*>(
                        std::to_address(out)
                    ); // FIXME(clang-tidy): reinterpret_cast usage
                    auto attempt = std::make_shared<std::function<void(int)>>();
                    *attempt = [this,
                                data_ptr,
                                LENGTH,
                                callback = std::move(callback),
                                iflags,
                                attempt](int res, std::uint32_t) mutable
                    {
                        attempt_async_quic_receive(
                            res,
                            data_ptr,
                            LENGTH,
                            attempt,
                            callback,
                            iflags
                        );
                    };

                    // Call to jumpstart the async receive process
                    (*attempt)(0);
                } else {
                    telemetry::otel.event("socket.async_receive.unsupported_protocol");
                    telemetry::fatal("SocketLib", "Unsupported protocol for async receive");
                }
            } else {
                telemetry::otel.event("socket.leverager_not_set", {{"site", "async_receive"}});
                telemetry::fatal(
                    "SocketLib",
                    "m_leverager is not set so async funtion calls cannot be used"
                );
            }
        } catch (...) {
            report_async_io_exception("async_receive", callback);
        }
    }

    /**
     * @brief Tears down SSL state and closes the native socket.
     * @note A no-op on an already-closed socket.
     */
    void sync_close()
    {
        // No-op on an already-closed/default-constructed Socket — nothing to tear down.
        if (m_socket != INVALID_SOCKET) {
            std::lock_guard ssl_lock{m_ssl_mutex};
            // TLS/QUIC: mark both directions shut, run the SSL shutdown handshake, then free
            // the SSL object, context, and (QUIC-only) the shared BIO.
            if constexpr (Protocol == Protocol::TLS || Protocol == Protocol::QUIC) {
                if (m_ssl != nullptr) {
                    // Best effort close_notify first — setting both shutdown flags before this
                    // call turns SSL_shutdown into a no-op, so peers saw an abrupt TCP close and
                    // logged a fatal SSL error instead of a clean teardown. One call only: the
                    // second call is the one that waits for the peer.
                    SSL_shutdown(m_ssl);
                    SSL_set_shutdown(m_ssl, SSL_RECEIVED_SHUTDOWN | SSL_SENT_SHUTDOWN);
                    SSL_free(m_ssl);
                }

                if (m_ssl_ctx != nullptr) {
                    SSL_CTX_free(m_ssl_ctx);
                }

                if constexpr (Protocol == Protocol::QUIC) {
                    if (m_bio != nullptr) {
                        BIO_free(m_bio);
                    }
                }
            }
            // Only close the actual fd if we own it outright — non-root QUIC connections share
            // their fd with the root socket, closing it here would break every other connection.
            if constexpr (Protocol != Protocol::QUIC || RootSocket) {
                if (closesocket(m_socket) == SOCKET_ERROR) {
                    telemetry::error("SocketLib", "Socket `{}` failed to close", m_socket);
                    telemetry::otel.event(
                        "socket.close_failed",
                        {{"fd", std::to_string(m_socket)}}
                    );
                }
            }

            m_socket = INVALID_SOCKET;

            telemetry::debug("SocketLib", "socket {} closed", m_socket);
        }
    }

    /**
     * @brief Tears down SSL state, then queues the fd close.
     * @param callback invoked with the close result.
     * @param iflags forwarded to the leverager.
     * @warning Non-root QUIC and already-closed sockets never invoke `callback`.
     */
    // bugprone-exception-escape: not `noexcept` (see below) — this method isn't a virtual
    // override, and the only concept that even names async_close() is interfaces::io::AsyncClose,
    // which requires a zero-argument `sock.async_close()` call; this overload takes a mandatory
    // `callback` with no default, so it can never satisfy that concept regardless of the
    // noexcept qualifier (confirmed no static_assert anywhere in the tree checks AsyncClose
    // against Socket, and the two call sites that invoke `.async_close()` with no arguments —
    // Sender/Receiver's on_released() — are templates never instantiated with Socket as the
    // Worker type). So nothing actually depends on this staying noexcept; dropping it is the
    // genuine fix, since the leverager's close() call and the user-supplied `callback` can both
    // legitimately throw.
    void async_close(std::function<void(bool)> callback, std::uint8_t iflags = 0)
    {
        if (m_socket != INVALID_SOCKET) {
            // Same SSL/BIO teardown as sync_close() — this part's still synchronous, only the
            // actual fd close below gets queued through the leverager.
            if constexpr (Protocol == Protocol::TLS || Protocol == Protocol::QUIC) {
                if (m_ssl != nullptr) {
                    SSL_set_shutdown(m_ssl, SSL_RECEIVED_SHUTDOWN | SSL_SENT_SHUTDOWN);
                    SSL_shutdown(m_ssl);
                    SSL_free(m_ssl);
                }

                if (m_ssl_ctx != nullptr) {
                    SSL_CTX_free(m_ssl_ctx);
                }

                if constexpr (Protocol == Protocol::QUIC) {
                    if (m_bio != nullptr) {
                        BIO_free(m_bio);
                    }
                }
            }

            // Same fd-ownership guard as sync_close() — queue the actual close only if this
            // socket owns the fd outright.
            if constexpr (Protocol != Protocol::QUIC || RootSocket) {
                m_leverager->get().close(
                    m_socket,
                    [this, callback = std::move(callback)](int res, std::uint32_t) mutable
                    {
                        if (res < 0) {
                            telemetry::warning(
                                "SocketLib",
                                "Socket `{}` failed to close",
                                m_socket
                            );
                            telemetry::otel.event(
                                "socket.close_failed",
                                {{"fd", std::to_string(m_socket)}}
                            );
                            callback(false);
                            return;
                        }
                        telemetry::debug("SocketLib", "socket {} closed", m_socket);
                        m_socket = INVALID_SOCKET;
                        callback(true);
                    },
                    iflags
                );
            }
        }
    }

    /**
     * @brief Issues `SHUT_RDWR`, skipping non-root QUIC.
     * @warning The trailing fatal call sits outside the guard, so every call terminates.
     */
    void shutdown()
    {
        // Root-owned fd only (mirrors sync_close()'s guard) — issue the actual SHUT_RDWR.
        if constexpr (Protocol != Protocol::QUIC || RootSocket) {
            if (m_socket != INVALID_SOCKET) {
                if (::shutdown(m_socket, SHUT_RDWR) == SOCKET_ERROR) {
                    telemetry::error("SocketLib", "Socket `{}` failed to shutdown", m_socket);
                    telemetry::otel.event(
                        "socket.shutdown_failed",
                        {{"fd", std::to_string(m_socket)}}
                    );
                }

                telemetry::debug("SocketLib", "socket {} shutdown", m_socket);
            }
        }

        // See the @warning above — this fatal() sits outside the if constexpr, so it fires on
        // every call, including ones that just shut down cleanly.
        telemetry::otel.event(
            "socket.shutdown_unconditional_fatal",
            {{"fd", std::to_string(m_socket)}}
        );
        telemetry::fatal("SocketLib", "Shutdown is not supported for QUIC or non-root sockets");
    }

    /**
     * @brief Queues a shutdown through the leverager.
     * @param callback invoked with the result, if the process survives.
     * @param iflags forwarded to the leverager.
     * @warning Same unconditional fatal at the end as `shutdown()`.
     */
    void async_shutdown(std::function<void(bool)> callback, std::uint8_t iflags = 0)
    {
        // Note the inverted guard vs shutdown() — see the @note above on that asymmetry.
        if constexpr (Protocol != Protocol::QUIC || !RootSocket) {
            if (m_socket != INVALID_SOCKET) {
                m_leverager->get().shutdown(
                    m_socket,
                    SHUT_RDWR,
                    [this, callback = std::move(callback)](int res, std::uint32_t) mutable
                    {
                        if (res < 0) {
                            telemetry::warning(
                                "SocketLib",
                                "Socket `{}` failed to shutdown",
                                m_socket
                            );
                            telemetry::otel.event(
                                "socket.shutdown_failed",
                                {{"fd", std::to_string(m_socket)}}
                            );
                            callback(false);
                            return;
                        }
                        telemetry::debug("SocketLib", "socket {} shutdown", m_socket);
                        callback(true);
                    },
                    iflags
                );
            }
        }

        // Same unconditional-fatal quirk as shutdown() — see its @warning.
        telemetry::otel.event(
            "socket.shutdown_unconditional_fatal",
            {{"fd", std::to_string(m_socket)}}
        );
        telemetry::fatal("SocketLib", "Shutdown is not supported for QUIC or non-root sockets");
    }

    /** @brief Returns the endpoint this socket targets. */
    [[nodiscard]] const Endpoint& get_endpoint() const noexcept
    {
        return m_endpoint;
    }

    /** @brief Returns a mutable endpoint reference. */
    Endpoint& get_endpoint() noexcept
    {
        return m_endpoint;
    }

    /**
     * @brief Returns the peer endpoint the last datagram came from.
     * @warning TLS/QUIC fall off the end without returning, which is undefined.
     * @return the peer endpoint for TCP and UDP only.
     */
    [[nodiscard]] Endpoint get_recived_endpoint() const
    {
        // TCP's peer never changes mid-connection, so the socket's own endpoint is the answer.
        if constexpr (Protocol == Protocol::TCP) {
            return get_endpoint();
        } else if constexpr (Protocol == Protocol::UDP) {
            // UDP: decode whoever the *last* datagram actually came from, which can differ
            // packet to packet.
            const auto* addr = reinterpret_cast<const SOCKADDR*>(
                &m_socket_input_buffer
            ); // FIXME(clang-tidy): reinterpret_cast usage
            return Endpoint{addr};
        }
    }

    /**
     * @brief Returns bytes waiting in the receive buffer.
     * @return pending count, 0 on a non-positive ioctl result.
     */
    [[nodiscard]] std::size_t get_pending_bytes() const
    {
        ioctl_setting pending_bytes = 0;
        if (ioctlsocket(m_socket, FIONREAD, &pending_bytes) < 0) {
            telemetry::error("SocketLib", "Failed to get pending bytes");
            telemetry::otel.event(
                "socket.get_pending_bytes_failed",
                {{"fd", std::to_string(m_socket)}}
            );
        }

        telemetry::debug("SocketLib", "socket {} pending {} bytes", m_socket, pending_bytes);

        // Only trust a strictly-positive count — collapse 0 and any unexpected negative value
        // down to a plain 0 rather than casting a negative into a huge unsigned number.
        if (pending_bytes > 0) {
            return static_cast<std::size_t>(pending_bytes);
        }
        return 0;
    }

    /**
     * @brief Rebuilds the ALPN wire list from `protocols`.
     * @param protocols names in preference order.
     * @warning Names over 255 bytes corrupt the length prefix instead of bailing.
     */
    void set_alpn_protos(const std::vector<std::string>& protocols)
    {
        // Full rebuild — wipe whatever ALPN wire format was there before.
        m_alpn_wire_format.clear();
        for (const auto& proto: protocols) {
            // See the @warning above — an oversized name only logs here, it doesn't skip the
            // entry, so the length prefix below can desync from the real byte count.
            if (proto.length() > 255) {
                telemetry::error("SocketLib", "ALPN protocol name invalid or too long");
                telemetry::otel.event("socket.alpn.name_invalid", {{"site", "set_alpn_protos"}});
            }

            telemetry::debug("SocketLib", "socket {} ALPN add {}", m_socket, proto);
            m_alpn_wire_format.push_back(static_cast<unsigned char>(proto.length()));
            m_alpn_wire_format.insert(m_alpn_wire_format.end(), proto.begin(), proto.end());
        }
    }

    /**
     * @brief Appends one ALPN protocol name.
     * @param ALPN name to add.
     * @note Correctly rejects empty or oversized names.
     */
    void add_alpn_proto(const std::string_view ALPN)
    {
        // Unlike set_alpn_protos()'s loop, this one actually bails on a bad name instead of
        // pushing a desynced entry.
        if (ALPN.empty() || ALPN.length() > 255) {
            telemetry::error("SocketLib", "ALPN protocol name invalid or too long");
            telemetry::otel.event("socket.alpn.name_invalid", {{"site", "add_alpn_proto"}});
            return;
        }

        telemetry::debug("SocketLib", "socket {} ALPN add {}", m_socket, ALPN);
        m_alpn_wire_format.push_back(static_cast<unsigned char>(ALPN.length()));
        m_alpn_wire_format.insert(m_alpn_wire_format.end(), ALPN.begin(), ALPN.end());
    }

    /**
     * @brief Selects peer verification before connecting.
     * @param verify false skips peer cert checks; call before `sync_connect()`.
     */
    void set_verify_peer(bool verify) noexcept
    {
        m_verify_peer = verify;
    }

    /** @brief Returns the compile-time protocol. */
    static enum Protocol get_protocol() noexcept
    {
        return Protocol;
    }

    /**
     * @brief Returns the owned fd.
     * @warning Callers can reassign it and break ownership.
     */
    SOCKET& get_fd() noexcept
    {
        return m_socket;
    }

    /** @brief Returns the owned fd. */
    [[nodiscard]] const SOCKET& get_fd() const noexcept
    {
        return m_socket;
    }

    /**
     * @brief Compares by native fd only.
     * @param other socket to compare against.
     * @return true when both wrap the same fd.
     */
    constexpr bool operator==(const Socket& other) const noexcept
    {
        return m_socket == other.m_socket;
    }

    /** @brief Reports whether the fd is valid. */
    [[nodiscard]] bool is_valid() const noexcept
    {
        return m_socket != INVALID_SOCKET;
    }

    /** @brief Truthy when the socket is valid. */
    operator bool() const noexcept
    {
        return is_valid();
    }

private:
    /**
     * @brief Finishes a landed async connect with TLS setup.
     * @param addr address the connect landed on.
     * @param callback caller's callback.
     */
    void complete_async_connect(
        addrinfo* addr,
        std::move_only_function<void(SocketStatus)>& callback
    )
    {
        m_socket_address_info = addr;

        if constexpr (Protocol == Protocol::TLS) {
            if (!setup_tls()) {
                callback(SocketStatus(VALUES::ERRORED));
                return;
            }
        } else if constexpr (Protocol == Protocol::QUIC) {
            add_quic_bio();
            if (!setup_quic()) {
                callback(SocketStatus(VALUES::ERRORED));
                return;
            }
        }

        telemetry::debug(
            "SocketLib",
            "socket {} connected {}:{}",
            m_socket,
            m_endpoint.get_address(),
            m_endpoint.get_port()
        );
        callback(SocketStatus(VALUES::VALID));
    }

    /**
     * @brief Reports the last failed connect attempt.
     * @param res negative errno from the last attempt.
     * @param callback caller's callback.
     */
    void report_final_async_connect_error(
        int res,
        std::move_only_function<void(SocketStatus)>& callback
    ) const
    {
        telemetry::warning("SocketLib", "socket {} no more addresses to try", m_socket);
        telemetry::otel.event(
            "socket.connect.no_more_addresses",
            {{"fd", std::to_string(m_socket)}}
        );
        if (res == -ETIMEDOUT) {
            telemetry::warning("SocketLib", "socket {} connect timed out", m_socket);
            telemetry::otel.event("socket.connect.timed_out", {{"fd", std::to_string(m_socket)}});
            callback(SocketStatus(VALUES::TIMED_OUT));
        } else if (res == -EWOULDBLOCK || res == -EAGAIN || res == -EINPROGRESS) {
            telemetry::warning(
                "SocketLib",
                "socket {} connect would have blocked, connection still in progress (not yet "
                "established)",
                m_socket
            );
            telemetry::otel.event("socket.connect.would_block", {{"fd", std::to_string(m_socket)}});
            callback(SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
        } else {
            telemetry::warning("SocketLib", "socket {} connect failed err={}", m_socket, res);
            telemetry::otel.event(
                "socket.connect.failed",
                {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(res)}}
            );
            callback(SocketStatus(VALUES::ERRORED));
        }
    }

    /**
     * @brief Opens a fresh socket for the next address.
     * @param addr next address to try.
     * @return true on success, false when creation failed.
     */
    [[nodiscard]] bool reopen_socket_for_connect_retry(addrinfo* addr)
    {
        m_socket = ::socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
        if (m_socket == INVALID_SOCKET) {
            telemetry::warning("SocketLib", "socket create failed for connect retry");
            telemetry::otel.event("socket.connect_retry.create_failed");
            return false;
        }

        set_non_blocking(true);
        return true;
    }

    /**
     * @brief Maps an SSL send error onto a status.
     * @param ssl_call_result value fed to `SSL_get_error`.
     * @return zero bytes plus the mapped status.
     */
    [[nodiscard]] std::pair<std::size_t, SocketStatus> map_send_ssl_error(int ssl_call_result) const
        requires(Protocol == Protocol::TLS || Protocol == Protocol::QUIC)
    {
        const int SSL_ERR = SSL_get_error(m_ssl, ssl_call_result);

        switch (SSL_ERR) {
            case SSL_ERROR_WANT_READ:
                {
                    telemetry::warning(
                        "SocketLib",
                        "Read on socket `{}` would have blocked (SSL - Pending: {}, Want: {})",
                        m_socket,
                        SSL_pending(m_ssl),
                        SSL_want(m_ssl)
                    );
                    telemetry::otel.event(
                        "socket.tls.send.want_read",
                        {{"fd", std::to_string(m_socket)}}
                    );
                    return std::make_pair(0, SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
                }
            case SSL_ERROR_WANT_WRITE:
                {
                    telemetry::warning(
                        "SocketLib",
                        "Write on socket `{}` would have blocked (SSL - Pending: {}, Want: {})",
                        m_socket,
                        SSL_pending(m_ssl),
                        SSL_want(m_ssl)
                    );
                    telemetry::otel.event(
                        "socket.tls.send.want_write",
                        {{"fd", std::to_string(m_socket)}}
                    );
                    return std::make_pair(0, SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
                }
            case SSL_ERROR_ZERO_RETURN:
                {
                    telemetry::debug("SocketLib", "socket {} cleanly disconnected", m_socket);
                    return std::make_pair(0, SocketStatus(VALUES::CLEANLY_DISCONNECTED));
                }
            case SSL_ERROR_SYSCALL:
                {
                    if (get_error_code() == EWOULDBLOCK) {
                        telemetry::warning(
                            "SocketLib",
                            "Sending on socket `{}` would have blocked, no data available "
                            "(SSL - Pending: {}, Want: {})",
                            m_socket,
                            SSL_pending(m_ssl),
                            SSL_want(m_ssl)
                        );
                        telemetry::otel.event(
                            "socket.tls.send.would_block",
                            {{"fd", std::to_string(m_socket)}}
                        );
                        return std::make_pair(
                            0,
                            SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED)
                        );
                    }

                    const auto ERR = get_error_code();
                    telemetry::warning(
                        "SocketLib",
                        "Socket `{}` critical failure in SSL_write_ex() with system error code "
                        "`{}`",
                        m_socket,
                        ERR
                    );
                    telemetry::otel.event(
                        "socket.tls.send.syscall_failure",
                        {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(ERR)}}
                    );
                    return std::make_pair(0, SocketStatus(VALUES::ERRORED, ERR));
                }
            default:
                {
                    telemetry::warning(
                        "SocketLib",
                        "Socket `{}` critical failure in SSL_write_ex() with SSL error code `{}`",
                        m_socket,
                        SSL_ERR
                    );
                    telemetry::otel.event(
                        "socket.tls.send.ssl_failure",
                        {{"fd", std::to_string(m_socket)}, {"ssl_error", std::to_string(SSL_ERR)}}
                    );
                    return std::make_pair(0, SocketStatus(VALUES::ERRORED, SSL_ERR));
                }
        }
    }

    /**
     * @brief Maps an SSL receive error onto a status.
     * @param ssl_call_result value fed to `SSL_get_error`.
     * @return zero bytes plus the mapped status.
     */
    [[nodiscard]] std::pair<std::size_t, SocketStatus>
    map_receive_ssl_error(int ssl_call_result) const
        requires(Protocol == Protocol::TLS || Protocol == Protocol::QUIC)
    {
        const int SSL_ERR = SSL_get_error(m_ssl, ssl_call_result);

        switch (SSL_ERR) {
            case SSL_ERROR_WANT_READ:
                {
                    // Steady state for a polled non-blocking TLS socket: no data yet. Deliberately
                    // silent — this fires on every scheduler pass.
                    return std::make_pair(0, SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
                }
            case SSL_ERROR_WANT_WRITE:
                {
                    // Same steady-state poll as WANT_READ above — silent.
                    return std::make_pair(0, SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
                }
            case SSL_ERROR_ZERO_RETURN:
                {
                    telemetry::debug("SocketLib", "socket {} cleanly disconnected", m_socket);
                    return std::make_pair(0, SocketStatus(VALUES::CLEANLY_DISCONNECTED));
                }
            case SSL_ERROR_SYSCALL:
                {
                    const auto ERR = get_error_code();
                    if (ERR == EWOULDBLOCK || ERR == EAGAIN) {
                        telemetry::warning(
                            "SocketLib",
                            "Receive on socket `{}` would have blocked, no data available "
                            "(SSL - Pending: {}, Want: {})",
                            m_socket,
                            SSL_pending(m_ssl),
                            SSL_want(m_ssl)
                        );
                        telemetry::otel.event(
                            "socket.tls.receive.would_block",
                            {{"fd", std::to_string(m_socket)}}
                        );
                        return std::make_pair(
                            0,
                            SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED)
                        );
                    }

                    telemetry::warning(
                        "SocketLib",
                        "Socket `{}` critical failure in SSL syscall, errno: {}",
                        m_socket,
                        ERR
                    );
                    telemetry::otel.event(
                        "socket.tls.receive.syscall_failure",
                        {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(ERR)}}
                    );
                    return std::make_pair(0, SocketStatus(VALUES::ERRORED, ERR));
                }
            default:
                {
                    telemetry::warning(
                        "SocketLib",
                        "Socket `{}` critical failure in SSL_read_ex with error code `{}`",
                        m_socket,
                        SSL_ERR
                    );
                    telemetry::otel.event(
                        "socket.tls.receive.ssl_failure",
                        {{"fd", std::to_string(m_socket)}, {"ssl_error", std::to_string(SSL_ERR)}}
                    );
                    return std::make_pair(0, SocketStatus(VALUES::ERRORED, SSL_ERR));
                }
        }
    }

    /**
     * @brief Computes receive flags for the requested wait mode.
     * @param wait requested wait mode.
     * @param waitall_flag `MSG_WAITALL`, or 0 where unsupported.
     * @return flags for the underlying receive call.
     */
    [[nodiscard]] int prepare_receive_wait_flags(WaitMode wait, int waitall_flag)
    {
        int flags = 0;

        if (WaitModeInfo::is_waiting(wait)) {
            flags = waitall_flag;
        } else {
#ifdef _WIN32
            set_non_blocking(true);
#else
            flags = MSG_DONTWAIT;
#endif
        }

        return flags;
    }

    /**
     * @brief Runs `SSL_read_ex`, allowing partial reads when not waiting.
     * @param wait requested wait mode.
     * @param dest destination buffer.
     * @param length max bytes to read.
     * @param received_bytes out-param filled by OpenSSL.
     * @return `SSL_read_ex`'s own return value.
     */
    int read_ssl_with_partial_mode_toggle(
        WaitMode wait,
        void* dest,
        std::size_t length,
        std::size_t& received_bytes
    )
        requires(Protocol == Protocol::TLS || Protocol == Protocol::QUIC)
    {
        if (!WaitModeInfo::is_waiting(wait)) {
            SSL_set_mode(
                m_ssl,
                SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER
            );
        }

        int ssl_call_result = SSL_read_ex(m_ssl, dest, length, &received_bytes);

        if (!WaitModeInfo::is_waiting(wait)) {
            SSL_clear_mode(
                m_ssl,
                SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER
            );
        }

        return ssl_call_result;
    }

    /**
     * @brief Classifies an async accept result, reporting failures.
     * @param res accepted fd on success, negative on error.
     * @param callback caller's callback.
     * @return true when `res` was a failure and the caller should bail.
     */
    [[nodiscard]] bool report_async_accept_failure(
        int res,
        std::move_only_function<void(Socket<Protocol>)>& callback
    ) const
    {
        if (res >= 0) {
            return false;
        }

        const auto ERR = get_error_code();

        if (ERR == EWOULDBLOCK || ERR == EAGAIN || ERR == EINTR) {
            // Normal steady state for a non-blocking accept poll — no log, this fires on every
            // scheduler pass.
            callback(Socket<Protocol>{});
            return true;
        }

        telemetry::warning("SocketLib", "Socket `{}` critical failure in async accept", m_socket);
        telemetry::otel.event(
            "socket.async_accept.critical_failure",
            {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(ERR)}}
        );
        callback(Socket<Protocol>{});
        return true;
    }

    /**
     * @brief Wraps an accepted client fd in server-side SSL.
     * @param client_fd freshly accepted fd, closed on failure.
     * @return the SSL object, or null after a logged failure.
     */
    [[nodiscard]] SSL* create_accepted_tls_ssl(SOCKET client_fd) const
        requires(Protocol == Protocol::TLS)
    {
        SSL* client_ssl = SSL_new(m_ssl_ctx);
        if (client_ssl == nullptr) {
            closesocket(client_fd);
            telemetry::warning("SocketLib", "Failed to create SSL object for accepted connection");
            telemetry::otel.event(
                "socket.tls.create_ssl_object_failed",
                {{"site", "async_accept"}}
            );
            return nullptr;
        }

        if (SSL_set_fd(client_ssl, client_fd) == 0) {
            SSL_free(client_ssl);
            closesocket(client_fd);
            telemetry::warning("SocketLib", "Failed to associate SSL object with accepted socket");
            telemetry::otel.event("socket.tls.set_fd_failed", {{"site", "async_accept"}});
            return nullptr;
        }

        SSL_set_accept_state(client_ssl);
        return client_ssl;
    }

    /**
     * @brief Attempts one connect against a resolved address.
     * @tparam CreateSocket true reopens the socket for the new family.
     * @param addr address to try.
     * @param timeout milliseconds to wait, 0 to block.
     * @return VALID on success, ERRORED on failure or timeout.
     */
    // readability-function-cognitive-complexity: genuinely fixed, not NOLINT'd — the
    // non-blocking connect's select()/getsockopt() wait dance is now wait_for_connect_result(), a
    // private method below, pulled out purely to bring this function's complexity down; logic and
    // ordering (including the timeout/retry behavior) are unchanged.
    template<bool CreateSocket = true>
    SocketStatus connect(addrinfo* addr, std::uint64_t timeout) noexcept
    {
        if constexpr (Protocol == Protocol::TCP || Protocol == Protocol::TLS) {
            // Retry path: the previous attempt's socket is for the wrong address family, close
            // it and open a fresh one for this candidate. First attempt reuses the ctor's socket.
            if constexpr (CreateSocket) {
                telemetry::debug("SocketLib", "socket {} closing to retry connect", m_socket);
                sync_close();
                m_socket_address_info = nullptr;
                m_socket = ::socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
            }

            if (m_socket == INVALID_SOCKET) {
                telemetry::warning("SocketLib", "Failed to create socket for connection attempt");
                telemetry::otel.event("socket.connect.create_socket_failed");
                return {VALUES::ERRORED};
            }

            m_socket_address_info = addr;

            // A timeout was requested — go non-blocking so the connect() below returns
            // immediately instead of blocking indefinitely, letting us select() with a deadline.
            if (timeout > 0) {
                set_non_blocking(true);
            }

            int err = ::connect(m_socket, addr->ai_addr, addr->ai_addrlen);
            if (err == SOCKET_ERROR) {
                err = get_error_code();

                // Non-blocking connect kicked off but hasn't finished — wait for it to become
                // writable (or error out) via select(), bounded by the caller's timeout.
                if (err == EINPROGRESS || err == EWOULDBLOCK || err == EAGAIN) {
                    telemetry::debug(
                        "SocketLib",
                        "socket {} connect in progress timeout={}ms",
                        m_socket,
                        timeout
                    );
                    err = wait_for_connect_result(timeout);
                }
            }

            // Restore blocking mode before returning either way — this is a synchronous helper,
            // no reason to leave the socket non-blocking behind the caller's back.
            if (timeout > 0) {
                set_non_blocking(false);
            }

            if (err != 0) {
                sync_close();
                m_socket_address_info = nullptr;
                telemetry::warning(
                    "SocketLib",
                    "Connect attempt on socket `{}` failed with error code `{}`",
                    m_socket,
                    err
                );
                telemetry::otel.event(
                    "socket.connect.attempt_failed",
                    {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(err)}}
                );
                return {VALUES::ERRORED};
            }

            telemetry::debug(
                "SocketLib",
                "socket {} connected {}:{}",
                m_socket,
                m_endpoint.get_address(),
                m_endpoint.get_port()
            );
            return {VALUES::VALID};
        } else {
            telemetry::otel.event(
                "socket.connect_unsupported_protocol",
                {{"site", "connect_attempt"}}
            );
            telemetry::fatal("SocketLib", "Connect is only supported for TCP and TLS protocols");
        }
    }

    /**
     * @brief Waits for a non-blocking connect and reads `SO_ERROR`.
     * @param timeout milliseconds to wait.
     * @return 0 on success, `ETIMEDOUT`, or the real error.
     */
    [[nodiscard]] int wait_for_connect_result(std::uint64_t timeout) const
    {
        struct timeval tv{};
        tv.tv_sec = static_cast<decltype(tv.tv_sec)>(timeout / 1'000);
        tv.tv_usec = static_cast<decltype(tv.tv_usec)>((timeout % 1'000) * 1'000);

        fd_set writefds;
        fd_set exceptfds;
        FD_ZERO(&writefds);
        FD_SET(m_socket, &writefds);
        FD_ZERO(&exceptfds);
        FD_SET(m_socket, &exceptfds);

        // Ready, timed out, or select() itself errored — pull the real connect result out of
        // SO_ERROR only in the "ready" case.
        int select_result =
            ::select(static_cast<int>(m_socket + 1), nullptr, &writefds, &exceptfds, &tv);
        if (select_result > 0) {
            int err = 0;
            socklen_t len = sizeof(err);
            if (getsockopt(
                    m_socket,
                    SOL_SOCKET,
                    SO_ERROR,
                    reinterpret_cast<char*>(&err),
                    &len
                ) < // FIXME(clang-tidy): reinterpret_cast usage
                0) {
                telemetry::error("SocketLib", "getsockopt failed after select");
                telemetry::otel.event(
                    "socket.getsockopt_failed",
                    {{"fd", std::to_string(m_socket)}}
                );
            }
            return err;
        }
        if (select_result == 0) {
            return ETIMEDOUT;
        }
        return get_error_code();
    }

    /** @brief Fills resolver hints for this protocol. */
    void init_address_info()
    {
        int sock_type{};
        int iprotocol{};

        // Stream+TCP for connection-oriented protocols, dgram+UDP for everything datagram-based
        // — QUIC rides on UDP at the transport layer even though it's a stream API up top.
        if constexpr (Protocol == Protocol::TCP || Protocol == Protocol::TLS) {
            sock_type = SOCK_STREAM;
            iprotocol = IPPROTO_TCP;
        } else if constexpr (Protocol == Protocol::UDP || Protocol == Protocol::QUIC) {
            sock_type = SOCK_DGRAM;
            iprotocol = IPPROTO_UDP;
        }

        m_address_info_hint = {};
        m_address_info_hint.ai_family = AF_UNSPEC;
        m_address_info_hint.ai_socktype = sock_type;
        m_address_info_hint.ai_protocol = iprotocol;
        m_address_info_hint.ai_flags = AI_ADDRCONFIG;
    }

    /**
     * @brief Wraps the UDP fd in a datagram BIO for QUIC.
     * @warning Proceeds with a null BIO when allocation fails.
     */
    void add_quic_bio()
    {
        // Wrap the existing UDP fd in a datagram BIO (BIO_NOCLOSE — this BIO doesn't own the
        // fd, sync_close()/async_close() still handle that), then mark it connected so OpenSSL
        // treats it like a point-to-point stream instead of routing per-datagram addresses.
        m_bio = BIO_new(BIO_s_datagram());
        if (m_bio == nullptr) {
            telemetry::error("SocketLib", "Failed to create BIO for QUIC socket");
            telemetry::otel.event("socket.quic.create_bio_failed");
        }
        BIO_set_fd(m_bio, static_cast<SOCKET>(m_socket), BIO_NOCLOSE);
        BIO_ctrl(m_bio, BIO_CTRL_DGRAM_SET_CONNECTED, 0, nullptr);

        telemetry::debug("SocketLib", "socket {} QUIC BIO ready", m_socket);
    }

    /**
     * @brief Probes whether the kernel accepts TLS ULP.
     * @return true when `TCP_ULP "tls"` works, false elsewhere, Windows included.
     */
    [[nodiscard]] static bool ktls_kernel_supported() noexcept
    {
#ifdef _WIN32
        return false;
#else
        static const bool SUPPORTED = []
        {
            int probe_fd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (probe_fd < 0) {
                return false;
            }
            constexpr char ULP_NAME[] = "tls";
            bool ok = ::setsockopt(probe_fd, IPPROTO_TCP, TCP_ULP, ULP_NAME, sizeof(ULP_NAME)) == 0;
            closesocket(probe_fd);
            return ok;
        }();
        return SUPPORTED;
#endif
    }

    /**
     * @brief Builds the client SSL context and object for TLS.
     * @return true when ready for the handshake.
     */
    bool setup_tls()
        requires(Protocol == Protocol::TLS)
    {
        // Client-side SSL_CTX first — bail immediately if OpenSSL can't even allocate one.
        m_ssl_ctx = SSL_CTX_new(TLS_client_method());
        if (m_ssl_ctx == nullptr) {
            telemetry::warning("SocketLib", "Failed to create SSL context");
            telemetry::otel.event("socket.tls.create_context_failed", {{"site", "setup_tls"}});
            return false;
        }

        SSL_CTX_set_info_callback(
            m_ssl_ctx,
            [](const SSL* ssl, int where, int ret)
            {
                if (where & SSL_CB_ALERT) {
                    const char* type = (where & SSL_CB_READ) ? "read" : "write";
                    telemetry::warning(
                        "SocketLib",
                        "SSL alert [{}] on socket {}: {} - {}",
                        type,
                        reinterpret_cast<const void*>(ssl),
                        SSL_alert_type_string_long(
                            ret
                        ), // FIXME(clang-tidy): reinterpret_cast usage
                        SSL_alert_desc_string_long(ret)
                    );
                    telemetry::otel.event(
                        "socket.tls.alert",
                        {{"direction", type},
                         {"alert_type", SSL_alert_type_string_long(ret)},
                         {"alert_desc", SSL_alert_desc_string_long(ret)}}
                    );
                }
            }
        );

        // Advertise ALPN protocols only if the caller configured any.
        if (!m_alpn_wire_format.empty()) {
            telemetry::debug("SocketLib", "ALPN protocols configured on TLS socket context");
            SSL_CTX_set_alpn_protos(
                m_ssl_ctx,
                m_alpn_wire_format.data(),
                m_alpn_wire_format.size()
            );
        }

        // Opt into kernel TLS offload only when the kernel actually supports it — see
        // ktls_kernel_supported()'s own doc comment for why this is checked directly rather than
        // just always setting the flag and trusting OpenSSL's fallback.
        if (ktls_kernel_supported()) {
            SSL_CTX_set_options(m_ssl_ctx, SSL_OP_ENABLE_KTLS);
        }

        // Require+verify the peer cert against the default trust store, unless the caller
        // opted out via set_verify_peer(false) — e.g. connecting to a self-signed dev cert.
        SSL_CTX_set_verify(m_ssl_ctx, m_verify_peer ? SSL_VERIFY_PEER : SSL_VERIFY_NONE, nullptr);
        SSL_CTX_set_default_verify_paths(m_ssl_ctx);

        // Context's ready — now build the actual SSL object and wire it to the connected fd.
        m_ssl = SSL_new(m_ssl_ctx);
        if (m_ssl == nullptr) {
            telemetry::warning("SocketLib", "Failed to create SSL object");
            telemetry::otel.event("socket.tls.create_ssl_object_failed", {{"site", "setup_tls"}});
            return false;
        }

        if (SSL_set_fd(m_ssl, m_socket) == 0) {
            telemetry::warning("SocketLib", "Failed to associate SSL object with socket");
            telemetry::otel.event("socket.tls.set_fd_failed", {{"site", "setup_tls"}});
            return false;
        }

        // SNI so the server can pick the right cert for virtual-hosted TLS.
        if (SSL_set_tlsext_host_name(m_ssl, m_endpoint.get_address().data()) != 1) {
            telemetry::warning("SocketLib", "Failed to set SNI hostname");
            telemetry::otel.event("socket.tls.set_sni_failed", {{"site", "setup_tls"}});
            return false;
        }

        telemetry::debug(
            "SocketLib",
            "socket {} TLS SSL ready SNI={}",
            m_socket,
            m_endpoint.get_address()
        );
        SSL_set_connect_state(m_ssl);
        return true;
    }

    /**
     * @brief Builds the client SSL context and object for QUIC.
     * @return true when ready for the handshake.
     */
    bool setup_quic()
        requires(Protocol == Protocol::QUIC)
    {
        // QUIC needs the datagram BIO wrapped around the socket before OpenSSL's QUIC stack has
        // anything to bind its SSL object to.
        add_quic_bio();

        m_ssl_ctx = SSL_CTX_new(OSSL_QUIC_client_method());
        if (m_ssl_ctx == nullptr) {
            telemetry::warning("SocketLib", "Failed to create SSL context for QUIC");
            telemetry::otel.event("socket.tls.create_context_failed", {{"site", "setup_quic"}});
            return false;
        }

        SSL_CTX_set_info_callback(
            m_ssl_ctx,
            [](const SSL* ssl, int where, int ret)
            {
                if (where & SSL_CB_ALERT) {
                    const char* type = (where & SSL_CB_READ) ? "read" : "write";
                    telemetry::warning(
                        "SocketLib",
                        "SSL alert [{}] on socket {}: {} - {}",
                        type,
                        reinterpret_cast<const void*>(ssl),
                        SSL_alert_type_string_long(
                            ret
                        ), // FIXME(clang-tidy): reinterpret_cast usage
                        SSL_alert_desc_string_long(ret)
                    );
                    telemetry::otel.event(
                        "socket.tls.alert",
                        {{"direction", type},
                         {"alert_type", SSL_alert_type_string_long(ret)},
                         {"alert_desc", SSL_alert_desc_string_long(ret)}}
                    );
                }
            }
        );

        // Same ALPN-if-configured + require-verified-peer setup as setup_tls().
        if (!m_alpn_wire_format.empty()) {
            telemetry::debug("SocketLib", "ALPN protocols configured on QUIC socket context");
            SSL_CTX_set_alpn_protos(
                m_ssl_ctx,
                m_alpn_wire_format.data(),
                m_alpn_wire_format.size()
            );
        }

        SSL_CTX_set_verify(m_ssl_ctx, SSL_VERIFY_PEER, nullptr);
        SSL_CTX_set_default_verify_paths(m_ssl_ctx);

        // Build the SSL object and hand it the BIO from add_quic_bio() above (QUIC has no
        // SSL_set_fd equivalent — it always talks through a BIO).
        m_ssl = SSL_new(m_ssl_ctx);
        if (m_ssl == nullptr) {
            telemetry::warning("SocketLib", "Failed to create SSL object for QUIC");
            telemetry::otel.event("socket.tls.create_ssl_object_failed", {{"site", "setup_quic"}});
            return false;
        }

        SSL_set_bio(m_ssl, m_bio, m_bio);

        // SNI, same reasoning as setup_tls().
        if (SSL_set_tlsext_host_name(m_ssl, m_endpoint.get_address().data()) != 1) {
            telemetry::warning("SocketLib", "Failed to set SNI hostname for QUIC");
            telemetry::otel.event("socket.tls.set_sni_failed", {{"site", "setup_quic"}});
            return false;
        }

        telemetry::debug(
            "SocketLib",
            "socket {} QUIC SSL ready SNI={}",
            m_socket,
            m_endpoint.get_address()
        );
        SSL_set_connect_state(m_ssl);
        return true;
    }

    /**
     * @brief Reports an escaped async I/O exception through `callback`.
     * @param operation_name caller name for the log.
     * @param callback caller's callback, skipped when already moved from.
     */
    void report_async_io_exception(
        const char* operation_name,
        std::move_only_function<void(std::size_t, SocketStatus)>& callback
    ) const noexcept
    {
        try {
            std::rethrow_exception(std::current_exception());
        } catch (const std::exception& caught_error) {
            try {
                telemetry::warning(
                    "SocketLib",
                    "Socket `{}` {} raised an exception: {}",
                    m_socket,
                    operation_name,
                    caught_error.what()
                );
                telemetry::otel.event(
                    "socket.async_io.exception",
                    {{"fd", std::to_string(m_socket)},
                     {"operation", std::string{operation_name}},
                     {"error", caught_error.what()}}
                );
            } catch (...) { // NOLINT(bugprone-empty-catch) — best-effort diagnostic only
            }
        } catch (...) {
            try {
                telemetry::warning(
                    "SocketLib",
                    "Socket `{}` {} raised an unknown exception",
                    m_socket,
                    operation_name
                );
                telemetry::otel.event(
                    "socket.async_io.unknown_exception",
                    {{"fd", std::to_string(m_socket)}, {"operation", std::string{operation_name}}}
                );
            } catch (...) { // NOLINT(bugprone-empty-catch) — best-effort diagnostic only
            }
        }
        if (callback) {
            try {
                callback(0, SocketStatus(VALUES::ERRORED));
            } catch (
                ...
            ) { // NOLINT(bugprone-empty-catch) — nowhere left to report a second failure to
            }
        }
    }

    /**
     * @brief Maps an async send completion onto a status.
     * @param sent_bytes bytes sent, negative on error.
     * @param callback caller's callback, invoked once.
     */
    void complete_async_send(
        int sent_bytes,
        std::move_only_function<void(std::size_t, SocketStatus)>& callback
    ) const
    {
        if (sent_bytes < 0) {
            const auto ERR = get_error_code();
            if (ERR == EWOULDBLOCK) {
                telemetry::warning(
                    "SocketLib",
                    "Send on socket `{}` would have blocked, no buffer space available",
                    m_socket
                );
                telemetry::otel.event(
                    "socket.async_send.would_block",
                    {{"fd", std::to_string(m_socket)}}
                );
                callback(0, SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
                return;
            }
            telemetry::warning(
                "SocketLib",
                "Socket `{}` critical failure when sending data async",
                m_socket
            );
            telemetry::otel.event(
                "socket.async_send.critical_failure",
                {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(ERR)}}
            );
            callback(0, SocketStatus(VALUES::ERRORED));
            return;
        }

        telemetry::debug("SocketLib", "socket {} sent {} bytes", m_socket, sent_bytes);
        callback(sent_bytes, SocketStatus(VALUES::VALID));
    }

    /**
     * @brief One QUIC send attempt in the re-arm loop.
     * @param res re-arm result, negative on failure.
     * @param buffer bytes to send.
     * @param length bytes in `buffer`.
     * @param attempt shared re-arm callback.
     * @param callback caller's callback.
     * @param iflags forwarded to the leverager.
     */
    void attempt_async_quic_send(
        int res,
        const std::byte* buffer,
        std::size_t length,
        std::shared_ptr<std::function<void(int)>>& attempt,
        std::move_only_function<void(std::size_t, SocketStatus)>& callback,
        std::uint8_t iflags
    )
        requires(Protocol == Protocol::QUIC)
    {
        // The re-arm itself failed — nothing left to retry.
        if (res < 0) {
            telemetry::warning(
                "SocketLib",
                "Socket `{}` async send attempt failed with error code `{}`",
                m_socket,
                res
            );
            telemetry::otel.event(
                "socket.async_send.attempt_failed",
                {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(res)}}
            );
            callback(0, SocketStatus(VALUES::ERRORED));
            return;
        }

        // Try the actual SSL write — success reports straight back through the callback, no more
        // re-arming needed.
        std::size_t sent_bytes = 0;
        int ret = SSL_write_ex(m_ssl, buffer, length, &sent_bytes);
        if (ret > 0) {
            telemetry::debug("SocketLib", "socket {} sent {} bytes", m_socket, sent_bytes);
            callback(sent_bytes, SocketStatus(VALUES::VALID));
            return;
        }

        // Not done — figure out what OpenSSL's waiting on and re-arm the leverager on that
        // direction, looping this same lambda until it lands or hard-fails.
        if (sent_bytes <= 0) {
            handle_async_send_ssl_wait(static_cast<int>(sent_bytes), attempt, callback, iflags);
        }
    }

    /**
     * @brief Classifies a QUIC send SSL error, then re-arms or reports.
     * @param ssl_call_result value fed to `SSL_get_error`.
     * @param attempt shared re-arm callback.
     * @param callback caller's callback.
     * @param iflags forwarded to the leverager.
     */
    void handle_async_send_ssl_wait(
        int ssl_call_result,
        std::shared_ptr<std::function<void(int)>>& attempt,
        std::move_only_function<void(std::size_t, SocketStatus)>& callback,
        std::uint8_t iflags
    )
        requires(Protocol == Protocol::QUIC)
    {
        const int SSL_ERR = SSL_get_error(m_ssl, ssl_call_result);

        switch (SSL_ERR) {
            case SSL_ERROR_WANT_READ:
                {
                    // Pre-existing dormant bug fixed here: the original inline version of this
                    // switch (Socket<QUIC> is never instantiated anywhere in the tree, so this was
                    // dead code no one ever compiled) only passed 2 args for this format string's 3
                    // placeholders, dropping SSL_want(m_ssl). Extracting this into its own method
                    // makes the format string a non-dependent expression the compiler checks
                    // eagerly (instead of being skipped as an uninstantiated `if constexpr`
                    // branch), which surfaced the mismatch as a hard error. Restoring the missing
                    // SSL_want(m_ssl) arg matches every sibling occurrence of this exact message
                    // elsewhere in the file (sync_send/sync_receive's WANT_READ case).
                    telemetry::warning(
                        "SocketLib",
                        "Read on socket `{}` would have blocked (SSL - Pending: {}, Want: {})",
                        m_socket,
                        SSL_pending(m_ssl),
                        SSL_want(m_ssl)
                    );
                    telemetry::otel.event(
                        "socket.tls.async_send.want_read",
                        {{"fd", std::to_string(m_socket)}}
                    );
                    m_leverager->get().recv(m_socket, nullptr, 0, 0, *attempt, iflags);
                    break;
                }
            case SSL_ERROR_WANT_WRITE:
                {
                    // Same dormant-bug fix as SSL_ERROR_WANT_READ above — restoring the dropped
                    // SSL_want(m_ssl) arg.
                    telemetry::warning(
                        "SocketLib",
                        "Write on socket `{}` would have blocked (SSL - Pending: {}, Want: {})",
                        m_socket,
                        SSL_pending(m_ssl),
                        SSL_want(m_ssl)
                    );
                    telemetry::otel.event(
                        "socket.tls.async_send.want_write",
                        {{"fd", std::to_string(m_socket)}}
                    );
                    m_leverager->get().send(m_socket, nullptr, 0, 0, *attempt, iflags);
                    break;
                }
            case SSL_ERROR_ZERO_RETURN:
                {
                    telemetry::debug("SocketLib", "socket {} cleanly disconnected", m_socket);
                    callback(0, SocketStatus(VALUES::CLEANLY_DISCONNECTED));
                    break;
                }
            case SSL_ERROR_SYSCALL:
                {
                    if (get_error_code() == EWOULDBLOCK) {
                        // Same dormant-bug fix as above — restoring the dropped SSL_want(m_ssl)
                        // arg.
                        telemetry::warning(
                            "SocketLib",
                            "Sending on socket `{}` would have blocked, no data available "
                            "(SSL - Pending: {}, Want: {})",
                            m_socket,
                            SSL_pending(m_ssl),
                            SSL_want(m_ssl)
                        );
                        telemetry::otel.event(
                            "socket.tls.async_send.would_block",
                            {{"fd", std::to_string(m_socket)}}
                        );
                        callback(0, SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
                        break;
                    }

                    telemetry::warning(
                        "SocketLib",
                        "Socket `{}` critical failure in SSL_write_ex() with system error code "
                        "`{}`",
                        m_socket,
                        get_error_code()
                    );
                    telemetry::otel.event(
                        "socket.tls.async_send.syscall_failure",
                        {{"fd", std::to_string(m_socket)},
                         {"error_code", std::to_string(get_error_code())}}
                    );
                    callback(0, SocketStatus(VALUES::ERRORED));
                    break;
                }
            default:
                {
                    telemetry::warning(
                        "SocketLib",
                        "Socket `{}` critical failure in SSL_write_ex() with SSL error code `{}`",
                        m_socket,
                        SSL_ERR
                    );
                    telemetry::otel.event(
                        "socket.tls.async_send.ssl_failure",
                        {{"fd", std::to_string(m_socket)}, {"ssl_error", std::to_string(SSL_ERR)}}
                    );
                    callback(0, SocketStatus(VALUES::ERRORED));
                }
        }
    }

    /**
     * @brief Maps an async receive completion onto a status.
     * @param received_bytes bytes received, negative on error.
     * @param callback caller's callback.
     */
    void complete_async_receive(
        int received_bytes,
        std::move_only_function<void(std::size_t, SocketStatus)>& callback
    ) const
    {
        if (received_bytes < 0) {
            const auto ERR = get_error_code();
            if (ERR == EWOULDBLOCK || ERR == EAGAIN) {
                telemetry::warning(
                    "SocketLib",
                    "Receive on socket `{}` would have blocked, no data available",
                    m_socket
                );
                telemetry::otel.event(
                    "socket.async_receive.would_block",
                    {{"fd", std::to_string(m_socket)}}
                );
                callback(0, SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
                return;
            }
            telemetry::warning(
                "SocketLib",
                "Socket `{}` critical failure in recv() syscall",
                m_socket
            );
            telemetry::otel.event(
                "socket.async_receive.critical_failure",
                {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(ERR)}}
            );
            callback(0, SocketStatus(VALUES::ERRORED));
        } else if (received_bytes == 0) {
            telemetry::debug("SocketLib", "socket {} cleanly disconnected", m_socket);
            callback(0, SocketStatus(VALUES::CLEANLY_DISCONNECTED));
        }
    }

    /**
     * @brief One QUIC receive attempt in the re-arm loop.
     * @param res re-arm result, negative on failure.
     * @param data_ptr destination buffer.
     * @param length max bytes to receive.
     * @param attempt shared re-arm callback.
     * @param callback caller's callback.
     * @param iflags forwarded to the leverager.
     */
    void attempt_async_quic_receive(
        int res,
        char* data_ptr,
        std::size_t length,
        std::shared_ptr<std::function<void(int)>>& attempt,
        std::move_only_function<void(std::size_t, SocketStatus)>& callback,
        std::uint8_t iflags
    )
        requires(Protocol == Protocol::QUIC)
    {
        // The re-arm itself failed — nothing left to retry.
        if (res < 0) {
            telemetry::warning(
                "SocketLib",
                "Socket `{}` async read attempt failed with error code `{}`",
                m_socket,
                res
            );
            telemetry::otel.event(
                "socket.async_receive.attempt_failed",
                {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(res)}}
            );
            callback(0, SocketStatus(VALUES::ERRORED));
            return;
        }

        // Try the actual SSL read — success reports straight back, no more re-arming needed.
        std::size_t received_bytes = 0;
        int ret = SSL_read_ex(m_ssl, data_ptr, length, &received_bytes);
        if (ret > 0) {
            telemetry::debug("SocketLib", "socket {} received {} bytes", m_socket, received_bytes);
            callback(received_bytes, SocketStatus(VALUES::VALID));
            return;
        }

        // Not done — same want-read/want-write re-arm loop as async_send()'s QUIC branch, just
        // recv-driven instead of send-driven.
        if (received_bytes <= 0) {
            handle_async_receive_ssl_wait(
                static_cast<int>(received_bytes),
                attempt,
                callback,
                iflags
            );
        }
    }

    /**
     * @brief Classifies a QUIC receive SSL error, then re-arms or reports.
     * @param ssl_call_result value fed to `SSL_get_error`.
     * @param attempt shared re-arm callback.
     * @param callback caller's callback.
     * @param iflags forwarded to the leverager.
     */
    void handle_async_receive_ssl_wait(
        int ssl_call_result,
        std::shared_ptr<std::function<void(int)>>& attempt,
        std::move_only_function<void(std::size_t, SocketStatus)>& callback,
        std::uint8_t iflags
    )
        requires(Protocol == Protocol::QUIC)
    {
        const int SSL_ERR = SSL_get_error(m_ssl, ssl_call_result);

        switch (SSL_ERR) {
            case SSL_ERROR_WANT_READ:
                {
                    // Same dormant dropped-argument bug as handle_async_send_ssl_wait()'s WANT_READ
                    // case (Socket<QUIC> is never instantiated anywhere in the tree, so this was
                    // dead code no one ever compiled) — restoring the missing SSL_want(m_ssl) arg
                    // to match every sibling occurrence of this message elsewhere in the file.
                    telemetry::warning(
                        "SocketLib",
                        "Read on socket `{}` would have blocked (SSL - Pending: {}, Want: {})",
                        m_socket,
                        SSL_pending(m_ssl),
                        SSL_want(m_ssl)
                    );
                    telemetry::otel.event(
                        "socket.tls.async_receive.want_read",
                        {{"fd", std::to_string(m_socket)}}
                    );
                    m_leverager->get().recv(m_socket, nullptr, 0, 0, *attempt, iflags);
                    break;
                }
            case SSL_ERROR_WANT_WRITE:
                {
                    // Same dormant-bug fix as SSL_ERROR_WANT_READ above.
                    telemetry::warning(
                        "SocketLib",
                        "Write on socket `{}` would have blocked (SSL - Pending: {}, Want: {})",
                        m_socket,
                        SSL_pending(m_ssl),
                        SSL_want(m_ssl)
                    );
                    telemetry::otel.event(
                        "socket.tls.async_receive.want_write",
                        {{"fd", std::to_string(m_socket)}}
                    );
                    m_leverager->get().send(m_socket, nullptr, 0, 0, *attempt, iflags);
                    break;
                }
            case SSL_ERROR_ZERO_RETURN:
                {
                    telemetry::debug("SocketLib", "socket {} cleanly disconnected", m_socket);
                    callback(0, SocketStatus(VALUES::CLEANLY_DISCONNECTED));
                    break;
                }
            case SSL_ERROR_SYSCALL:
                {
                    auto err = get_error_code();
                    if (err == EWOULDBLOCK) {
                        // Same dormant-bug fix as above — restoring the dropped SSL_want(m_ssl)
                        // arg.
                        telemetry::warning(
                            "SocketLib",
                            "Receive on socket `{}` would have blocked, no data available "
                            "(SSL - Pending: {}, Want: {})",
                            m_socket,
                            SSL_pending(m_ssl),
                            SSL_want(m_ssl)
                        );
                        telemetry::otel.event(
                            "socket.tls.async_receive.would_block",
                            {{"fd", std::to_string(m_socket)}}
                        );
                        callback(0, SocketStatus(VALUES::NON_BLOCKING_WOULD_HAVE_BLOCKED));
                        break;
                    }

                    telemetry::warning(
                        "SocketLib",
                        "Socket `{}` critical failure in SSL syscall, errno: {}",
                        m_socket,
                        err
                    );
                    telemetry::otel.event(
                        "socket.tls.async_receive.syscall_failure",
                        {{"fd", std::to_string(m_socket)}, {"error_code", std::to_string(err)}}
                    );
                    callback(0, SocketStatus(VALUES::ERRORED));
                    break;
                }
            default:
                {
                    telemetry::warning(
                        "SocketLib",
                        "Socket `{}` critical failure in SSL_read_ex with error code `{}`",
                        m_socket,
                        SSL_ERR
                    );
                    telemetry::otel.event(
                        "socket.tls.async_receive.ssl_failure",
                        {{"fd", std::to_string(m_socket)}, {"ssl_error", std::to_string(SSL_ERR)}}
                    );
                    callback(0, SocketStatus(VALUES::ERRORED));
                }
        }
    }

    SOCKET m_socket;
    SSL* m_ssl;
    // One SSL object, potentially two threads: the sync flows read on the receiver contract and
    // write on the sender contract, and an OpenSSL SSL object is not safe for concurrent use —
    // overlapping SSL_read_ex/SSL_write_ex corrupts the record layer (fatal decode_error alerts,
    // SSL_ERROR_SSL on the next read). Serialize every sync TLS/QUIC call on this.
    mutable std::mutex m_ssl_mutex;
    SSL_CTX* m_ssl_ctx;
    BIO* m_bio;
    Endpoint m_endpoint;
    addrinfo m_address_info_hint;
    addrinfo* m_address_info_result;
    addrinfo* m_socket_address_info;
    sockaddr_storage m_socket_input_buffer;
    socklen_t m_socket_input_buffer_length;
    std::vector<unsigned char> m_alpn_wire_format;
    std::optional<std::reference_wrapper<leverage::Leverager<leverage::Context>>> m_leverager;
    bool m_ktls_tx;
    bool m_ktls_rx;
    bool m_verify_peer{true};
    [[no_unique_address]] OsPayload m_os;
};

} // namespace io::base::socket
