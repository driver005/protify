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

export module io_base_engine:sonic_address_info;

import std;


export namespace io::base::socket {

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

} // namespace io::base::socket
