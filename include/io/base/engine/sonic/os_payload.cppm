module;

#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <cerrno>
#include <winsock2.h>
#include <ws2tcpip.h>

export module io_base_engine:sonic_os_payload;

import std;
import :sonic_wsa;

export namespace io::base::socket {

class OsPayload
{
    std::shared_ptr<WsaSession> wsa_ptr;

public:
    /**
     * @brief Starts a per-socket WinSock session.
     * @note Empty `std::monostate` on posix, so this ctor is win32-only.
     */
    OsPayload() :
        wsa_ptr{std::make_shared<WsaSession>()}
    {
    }

    /** @brief Defaulted move; shares the WSA session ownership. */
    OsPayload(OsPayload&&) noexcept = default;
    /** @brief Defaulted move-assign; mirrors the move ctor. */
    OsPayload& operator=(OsPayload&&) noexcept = default;

    /** @brief Deleted; sockets move, they do not duplicate their payload. */
    OsPayload(const OsPayload&) = delete;
    /** @brief Deleted; mirrors the copy ctor. */
    OsPayload& operator=(const OsPayload&) = delete;
};

} // namespace io::base::socket
