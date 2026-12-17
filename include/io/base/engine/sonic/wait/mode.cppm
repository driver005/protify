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

export module io_base_engine:sonic_wait_mode;

import std;


export namespace io::base::socket {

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

} // namespace io::base::socket
