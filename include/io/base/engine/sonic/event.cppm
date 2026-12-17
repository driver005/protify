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

export module io_base_engine:sonic_event;

import std;


export namespace io::base::socket {

enum class Event : std::uint8_t
{
    READ = 0x1,
    WRITE = 0x2,
    EXCEPT = 0x4
};

} // namespace io::base::socket
