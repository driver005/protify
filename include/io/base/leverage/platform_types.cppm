module;

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
    // break
    #include <cerrno>
    #include <ctime>
    #include <mswsock.h>
    #include <windows.h>
    #pragma comment(lib, "ws2_32.lib")
    #pragma comment(lib, "mswsock.lib")

#else
    #include <cerrno>
    #include <linux/time_types.h>
    #include <sys/socket.h>
    #include <sys/stat.h>
    #include <sys/uio.h>
    #include <unistd.h>
#endif

export module io_base_leverage:platform_types;

import std;
import shared;

export namespace io::base::leverage {

#ifdef _WIN32
using native_fd_t = HANDLE;
using socket_t = SOCKET;
constexpr socket_t invalid_socket = INVALID_SOCKET;
#else
using native_fd_t = int;
using socket_t = int;
constexpr socket_t INVALID_SOCKET_VALUE = -1;
#endif

#ifdef _WIN32

class iovec
{
public:
    void* iov_base;
    size_t iov_len;
};

// statx compatibility
class statx
{
public:
    std::uint32_t stx_mask;
    std::uint32_t stx_blksize;
    std::uint64_t stx_attributes;
    std::uint32_t stx_nlink;
    std::uint32_t stx_uid;
    std::uint32_t stx_gid;
    std::uint16_t stx_mode;
    std::uint16_t __spare0[1];
    std::uint64_t stx_ino;
    std::uint64_t stx_size;
    std::uint64_t stx_blocks;
    std::uint64_t stx_attributes_mask;
    struct ::timespec stx_atime;
    struct ::timespec stx_btime;
    struct ::timespec stx_ctime;
    struct ::timespec stx_mtime;
    std::uint32_t stx_rdev_major;
    std::uint32_t stx_rdev_minor;
    std::uint32_t stx_dev_major;
    std::uint32_t stx_dev_minor;
    std::uint64_t __spare2[14];
};

// timespec for Windows
class __kernel_timespec
{
public:
    long long tv_sec;
    long long tv_nsec;
};

// sockaddr compatibility (already in winsock)
class msghdr
{
public:
    void* msg_name;           // Optional address
    unsigned int msg_namelen; // Size of address
    struct iovec* msg_iov;    // Scatter/gather array
    size_t msg_iovlen;        // # elements in msg_iov
    void* msg_control;        // Ancillary data
    size_t msg_controllen;    // Ancillary data buffer len
    int msg_flags;            // Flags on received message
};

using ::sockaddr;
using ::socklen_t;

// File flags
constexpr int AT_FDCWD = -100;
constexpr int O_RDONLY = 0x00'00;
constexpr int O_WRONLY = 0x00'01;
constexpr int O_RDWR = 0x00'02;
constexpr int O_CREAT = 0x01'00;
constexpr int O_TRUNC = 0x02'00;
constexpr int O_APPEND = 0x04'00;
constexpr int O_NONBLOCK = 0x10'00;
constexpr int O_CLOEXEC = 0x20'00;

// Mode flags
using mode_t = unsigned int;
constexpr mode_t S_IRUSR = 0400;
constexpr mode_t S_IWUSR = 0200;
constexpr mode_t S_IXUSR = 0100;
constexpr mode_t S_IRGRP = 0040;
constexpr mode_t S_IWGRP = 0020;
constexpr mode_t S_IXGRP = 0010;
constexpr mode_t S_IROTH = 0004;
constexpr mode_t S_IWOTH = 0002;
constexpr mode_t S_IXOTH = 0001;
constexpr mode_t S_IRWXU = 0700;
constexpr mode_t S_IRWXG = 0070;
constexpr mode_t S_IRWXO = 0007;
constexpr mode_t S_ISUID = 04000;
constexpr mode_t S_ISGID = 02000;
constexpr mode_t S_ISVTX = 01000;
constexpr mode_t ACCESSPERMS = 0777;

// Poll flags
// constexpr short POLLIN = 0x0001;
// constexpr short POLLOUT = 0x0004;
// constexpr short POLLERR = 0x0008;
// constexpr short POLLHUP = 0x0010;
// constexpr short POLLNVAL = 0x0020;

// Shutdown flags
constexpr int SHUT_RD = 0;
constexpr int SHUT_WR = 1;
constexpr int SHUT_RDWR = 2;

// Sync flags
constexpr unsigned SYNC_FILE_RANGE_WAIT_BEFORE = 1;
constexpr unsigned SYNC_FILE_RANGE_WRITE = 2;
constexpr unsigned SYNC_FILE_RANGE_WAIT_AFTER = 4;

// Statx flags
constexpr int AT_SYMLINK_NOFOLLOW = 0x1'00;
constexpr int AT_NO_AUTOMOUNT = 0x2'00;
constexpr int AT_EMPTY_PATH = 0x4'00;
constexpr unsigned STATX_TYPE = 0x00'01;
constexpr unsigned STATX_MODE = 0x00'02;
constexpr unsigned STATX_NLINK = 0x00'04;
constexpr unsigned STATX_UID = 0x00'08;
constexpr unsigned STATX_GID = 0x00'10;
constexpr unsigned STATX_ATIME = 0x00'20;
constexpr unsigned STATX_MTIME = 0x00'40;
constexpr unsigned STATX_CTIME = 0x00'80;
constexpr unsigned STATX_INO = 0x01'00;
constexpr unsigned STATX_SIZE = 0x02'00;
constexpr unsigned STATX_BLOCKS = 0x04'00;
constexpr unsigned STATX_BASIC_STATS = 0x07'FF;
constexpr unsigned STATX_BTIME = 0x08'00;
constexpr unsigned STATX_ALL = 0x0F'FF;

// Splice flags
constexpr unsigned SPLICE_F_MOVE = 1;
constexpr unsigned SPLICE_F_NONBLOCK = 2;
constexpr unsigned SPLICE_F_MORE = 4;
constexpr unsigned SPLICE_F_GIFT = 8;

// Rename flags
constexpr unsigned RENAME_NOREPLACE = 1;
constexpr unsigned RENAME_EXCHANGE = 2;
constexpr unsigned RENAME_WHITEOUT = 4;

// Unlink flags
constexpr unsigned AT_REMOVEDIR = 0x2'00;

// Link flags
constexpr int AT_SYMLINK_FOLLOW = 0x4'00;

// Socket flags
// constexpr int SOCK_STREAM = 1;
// constexpr int SOCK_DGRAM = 2;
// constexpr int SOCK_NONBLOCK = 0x800;
// constexpr int SOCK_CLOEXEC = 0x1000;
// constexpr int AF_UNSPEC = 0;
// constexpr int AF_UNIX = 1;
// constexpr int AF_INET = 2;
// constexpr int AF_INET6 = 23;
// constexpr int IPPROTO_TCP = 6;
// constexpr int IPPROTO_UDP = 17;

// // Send/Recv flags
// constexpr int MSG_OOB = 0x1;
// constexpr int MSG_PEEK = 0x2;
// constexpr int MSG_DONTROUTE = 0x4;
// constexpr int MSG_CTRUNC = 0x8;
// constexpr int MSG_TRUNC = 0x10;
// constexpr int MSG_DONTWAIT = 0x20;
// constexpr int MSG_EOR = 0x40;
// constexpr int MSG_WAITALL = 0x100;
// constexpr int MSG_NOSIGNAL = 0x4000;

// Fsync flags
constexpr unsigned FSYNC_DATASYNC = 1;

// Type aliases
using off_t = long long;
using off64_t = long long;
using loff_t = long long;
using ssize_t = long long;

// timespec
class timespec
{
public:
    long long tv_sec;
    long long tv_nsec;
};

#endif // _WIN32

using completion_callback = std::move_only_function<void(int)>;

} // namespace io::base::leverage
