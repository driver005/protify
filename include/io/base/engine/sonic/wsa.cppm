module;

#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <cerrno>
#include <winsock2.h>
#include <ws2tcpip.h>

export module io_base_engine:sonic_wsa;

import std;
import error;
import :sonic_consts;

export namespace io::base::socket {

class WsaSession
{
public:
    /// data storage
    WSADATA wsa_data;

    /// Startup
    WsaSession() :
        wsa_data{}
    {
        if (const auto status = WSAStartup(MAKEWORD(2, 2), &wsa_data); status != 0) {
            std::string error_message;
            switch (
                status) // https://docs.microsoft.com/en-us/windows/win32/api/winsock/nf-winsock-wsastartup#return-value
            {
                default:
                    error_message = "Unknown error happened.";
                    break;
                case WSASYSNOTREADY:
                    error_message = "The underlying network subsystem is not ready for "
                                    "network communication.";
                    break;
                case WSAVERNOTSUPPORTED: // unlikely, we specify 2.2!
                    error_message = " The version of Windows Sockets support requested "
                                    "(2.2)"
                                    " is not provided by this particular Windows Sockets "
                                    "implementation. ";
                    break;
                case WSAEINPROGRESS:
                    error_message = "A blocking Windows Sockets 1.1 operation is in progress.";
                    break;
                case WSAEPROCLIM:
                    error_message = "A limit on the number of tasks supported by the "
                                    "Windows Sockets implementation has been reached.";
                    break;
                case WSAEFAULT:
                    error_message = "The lpWSAData parameter is not a valid pointer.";
                    break;
            }
            error::handle_error(error_message);
        }
        if constexpr (DEBUG) {
            std::cerr << "Initialized Windows Socket API\n";
        }
    }

    WsaSession(const WsaSession&) = delete;
    WsaSession& operator=(const WsaSession&) = delete;
    WsaSession(WsaSession&&) = delete;
    WsaSession& operator=(WsaSession&&) = delete;

    ~WsaSession()
    {
        WSACleanup();
        if constexpr (DEBUG) {
            std::cerr << "Cleanup Windows Socket API\n";
        }
    }
};

} // namespace io::base::socket
