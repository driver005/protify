module;

#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

export module io_base_engine:sonic_posix_types;

import std;

export namespace io::base::socket {



using ioctl_setting = int;
using buffsize_t = size_t;

using SOCKET = int;
using SOCKADDR_IN = sockaddr_in;
using SOCKADDR = sockaddr;
using IN_ADDR = in_addr;

using OsPayload = std::monostate;

} // namespace io::base::socket
