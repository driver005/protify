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

export module io_base_engine:sonic_socket_status;

import std;


export namespace io::base::socket {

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

} // namespace io::base::socket
