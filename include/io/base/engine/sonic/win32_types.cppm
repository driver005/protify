module;

#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <cerrno>
#include <winsock2.h>
#include <ws2tcpip.h>

export module io_base_engine:sonic_win32_types;

import std;

export namespace io::base::socket {



using ioctl_setting = u_long;
using buffsize_t = int;

// Handle WinSock2/Windows Socket API initialization and cleanup
#pragma comment(lib, "Ws2_32.lib")

// taken from:
// https://github.com/rxi/dyad/blob/915ae4939529b9aaaf6ebfd2f65c6cff45fc0eac/src/dyad.c#L58

} // namespace io::base::socket
