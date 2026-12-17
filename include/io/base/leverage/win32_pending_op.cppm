module;

#ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
#endif
#include <mswsock.h>
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "mswsock.lib")

export module io_base_leverage:win32_pending_op;

import std;
import :types;

export namespace io::base::leverage {

class pending_op
{
public:
    completion_callback callback;
    void* buffer = nullptr;
    unsigned buffer_size = 0;
    off_t offset = 0;
    int op_type = 0;
    OVERLAPPED overlapped{};
    HANDLE handle = nullptr;
    socket_t socket = invalid_socket;
    WSABUF wsabuf{};
    std::array<char, 2 * (sizeof(sockaddr_in) + 16)> accept_buffer{};
};

} // namespace io::base::leverage
