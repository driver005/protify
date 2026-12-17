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

export module io_base_engine:sonic_protocol;

import std;


export namespace io::base::socket {

enum class Protocol : std::uint8_t
{
    TCP = 0,
    UDP = 1,
    TLS = 2,
    QUIC = 3
};

} // namespace io::base::socket
