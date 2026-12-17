module;

#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <cerrno>
#include <winsock2.h>
#include <ws2tcpip.h>

export module io_base_engine:sonic_win32_ops;

import std;
import error;

export namespace io::base::socket {

inline const char* inet_ntop(int af, const void* src, char* dst, socklen_t size)
{
    union
    {
        struct sockaddr sa;
        struct sockaddr_in sai;
        struct sockaddr_in6 sai6;
    } addr;

    int res;
    // zero the whole union first so whichever member we don't touch below stays clean
    memset(&addr, 0, sizeof(addr));
    addr.sa.sa_family = (unsigned short)af;
    // copy the raw address bytes into the right union member depending on v4 vs v6
    if (af == AF_INET6) {
        memcpy(&addr.sai6.sin6_addr, src, sizeof(addr.sai6.sin6_addr));
    } else {
        memcpy(&addr.sai.sin_addr, src, sizeof(addr.sai.sin_addr));
    }
    // let WinSock cook — it does the actual address-to-string formatting, no native inet_ntop
    // here
    res = WSAAddressToStringA(&addr.sa, sizeof(addr), 0, dst, reinterpret_cast<LPDWORD>(&size));
    if (res != 0) {
        return NULL;
    }
    return dst;
}

/// Return the last error code
inline int get_error_code()
{
    const auto error = WSAGetLastError();

    // We need to posixify the values that we are actually using inside this header.
    switch (error) {
        case WSAEWOULDBLOCK:
            return EWOULDBLOCK;
        case WSAEBADF:
            return EBADF;
        case WSAEINTR:
            return EINTR;
        default:
            return error;
    }
}

inline void set_non_blocking_impl(SOCKET socket, bool non_blocking)
{
    // FIONBIO takes a u_long in/out mode flag rather than a bitmask like posix's O_NONBLOCK
    u_long mode = non_blocking ? 1 : 0;
    if (ioctlsocket(socket, FIONBIO, &mode) < 0) {
        error::handle_error("Failed to set socket non-blocking");
    }
}

} // namespace io::base::socket
