module;

#include <cstdint>

export module io_base_leverage:op_type;

import std;

export namespace io::base::leverage {

enum class op_type : std::uint8_t
{
    READ,
    WRITE,
    READV,
    WRITEV,
    FSYNC,
    CLOSE,
    OPENAT,
    ACCEPT,
    CONNECT,
    RECV,
    SEND,
    RECVMSG,
    SENDMSG,
    POLL,
    TIMEOUT,
    NOP,
    STATX,
    SPLICE,
    TEE,
    SHUTDOWN,
    RENAMEAT,
    MKDIRAT,
    SYMLINKAT,
    LINKAT,
    UNLINKAT,
    MSG_RING,
};

} // namespace io::base::leverage
