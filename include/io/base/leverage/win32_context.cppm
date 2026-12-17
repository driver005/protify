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

export module io_base_leverage:win32_context;

import std;
import :types;
import :panic;
import :win32_types;
import :win32_pending_op;

export namespace io::base::leverage {

class Context
{
public:
    /**
     * @brief Builds the IOCP port and resolves `ConnectEx`/`AcceptEx` immediately.
     * @param entries concurrency hint for `CreateIoCompletionPort` (0 lets the OS pick).
     * @throws std::system_error via `Panic{}()` if the port can't be created.
     */
    explicit Context(int entries) :
        m_iocp_handle{nullptr},
        m_pending_ops{0},
        m_connect_ex_ptr{nullptr},
        m_accept_ex_ptr{nullptr}
    {
        init(entries);
    };

    /** @brief Closes the IOCP handle via `cleanup()`. */
    ~Context() noexcept
    {
        cleanup();
    };

    /** @brief Deleted: copying an owning IOCP handle would double-close it. */
    Context(const Context&) = delete;
    /** @brief Deleted: same reasoning as the copy ctor. */
    Context& operator=(const Context&) = delete;
    /** @brief Deleted: in-flight `OVERLAPPED` ops reference this instance. */
    Context(Context&&) = delete;
    /** @brief Deleted, mirroring the move ctor. */
    Context& operator=(Context&&) = delete;

    /**
     * @brief Creates the IOCP handle and loads the `ConnectEx`/`AcceptEx` pointers.
     * @param entries concurrency hint for `CreateIoCompletionPort`.
     * @throws std::system_error via `Panic{}()` if the port can't be created.
     */
    void init(int entries)
    {
        // WinSock has to be up before anything else here can touch sockets
        init_wsa();

        // the completion port itself — everything async gets associated with this handle
        m_iocp_handle =
            CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, static_cast<DWORD>(entries));
        if (!m_iocp_handle) {
            Panic{}("CreateIoCompletionPort", static_cast<int>(GetLastError()));
        }

        // resolve ConnectEx/AcceptEx now so async_connect()/async_accept() have them ready
        load_extension_functions();
    };

    /** @brief Closes `m_iocp_handle` if live and nulls it; safe to call repeatedly. */
    void cleanup() noexcept
    {
        // bet — this guard makes double-calling (dtor + manual cleanup) harmless
        if (m_iocp_handle) {
            CloseHandle(m_iocp_handle);
            m_iocp_handle = nullptr;
        }
    };

    /**
     * @brief Stashes `op`'s address in its `OVERLAPPED.hEvent` and hands ownership to the OS.
     * @warning `release()` leaks the pointer on purpose; an op that never completes leaks.
     * @param op the pending operation; ownership transfers to the completion port.
     */
    void submit_async(std::unique_ptr<pending_op> op)
    {
        // stash the op's own address in its OVERLAPPED so process_completions() can find its
        // way back from the completion packet alone
        op->overlapped.hEvent = std::bit_cast<HANDLE>(op.get());
        m_pending_ops.fetch_add(1);

        // hand ownership off to the OS/completion port — reclaimed manually later
        // NOLINTNEXTLINE(bugprone-unused-return-value)
        op.release();
    };

    /**
     * @brief Pulls completion packets, reclaims each `pending_op`, and fires its callback.
     * @param timeout_ms per-iteration wait; `INFINITE` blocks. 0 drains one pass and returns.
     */
    void process_completions(DWORD timeout_ms)
    {
        DWORD bytes_transferred;
        ULONG_PTR completion_key;
        LPOVERLAPPED overlapped;

        while (true) {
            BOOL result = GetQueuedCompletionStatus(
                m_iocp_handle,
                &bytes_transferred,
                &completion_key,
                &overlapped,
                timeout_ms
            );

            // no completion and no overlapped pointer means the wait itself timed out/failed
            // with nothing pending — nothing to reclaim, stop looping
            if (!result && !overlapped) {
                break;
            }

            // walk back from the OVERLAPPED to the pending_op that submit_async() stashed it in
            auto* op = std::bit_cast<pending_op*>(overlapped->hEvent);

            // success carries the byte count; failure carries a negative GetLastError()
            int op_result;
            if (result) {
                op_result = static_cast<int>(bytes_transferred);
            } else {
                op_result = -static_cast<int>(GetLastError());
            }

            // reclaim ownership of the op and fire its callback with the result
            auto callback = std::move(op->callback);
            delete op;

            m_pending_ops.fetch_sub(1);

            if (callback) {
                callback(op_result);
            }

            // timeout_ms == 0 is the poll() contract — one non-blocking pass and done
            if (timeout_ms == 0) {
                break;
            }
        }
    };

    /**
     * @brief The raw IOCP handle for `CreateIoCompletionPort`/`PostQueuedCompletionStatus`.
     * @return the completion port handle.
     */
    [[nodiscard]] HANDLE get_iocp_handle() const noexcept
    {
        return m_iocp_handle;
    }

    /**
     * @brief The resolved `ConnectEx` pointer.
     * @return the pointer, or null if `load_extension_functions()` never ran or failed.
     */
    [[nodiscard]] LPFN_CONNECTEX get_connect_ex() const noexcept
    {
        return m_connect_ex_ptr;
    }

    /**
     * @brief The resolved `AcceptEx` pointer.
     * @return the pointer, or null if `load_extension_functions()` never ran or failed.
     */
    [[nodiscard]] LPFN_ACCEPTEX get_accept_ex() const noexcept
    {
        return m_accept_ex_ptr;
    }

    /**
     * @brief Reinterprets a posix-style int fd as a `HANDLE`; a pure bit-cast, no conversion.
     * @param fd the descriptor to reinterpret.
     * @return `fd` reinterpreted as a `HANDLE`.
     */
    [[nodiscard]] HANDLE fd_to_handle(int fd) const
    {
        return reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(fd));
    };

private:
    HANDLE m_iocp_handle;
    std::atomic<int> m_pending_ops;
    LPFN_CONNECTEX m_connect_ex_ptr;
    LPFN_ACCEPTEX m_accept_ex_ptr;
    bool m_wsa_initialized{false};

    /**
     * @brief Runs `WSAStartup` once process-wide, guarded by `m_wsa_initialized`.
     * @warning Not thread-safe: the guard is a plain `bool`, so first-use races are UB.
     */
    void init_wsa()
    {
        // one-shot guard — WSAStartup only needs to run once per process
        if (!m_wsa_initialized) {
            WSADATA wsaData;
            WSAStartup(MAKEWORD(2, 2), &wsaData);
            m_wsa_initialized = true;
        }
    };

    /**
     * @brief Resolves the `ConnectEx`/`AcceptEx` pointers via `WSAIoctl` on a throwaway socket.
     * @warning Failures are silent; a null pointer only crashes later in accept/connect.
     */
    void load_extension_functions()
    {
        // ConnectEx/AcceptEx aren't linkable directly — need a live socket handle just to ask
        // WSAIoctl for their addresses
        SOCKET dummy = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (dummy == INVALID_SOCKET) {
            return;
        }

        // resolve ConnectEx's pointer via its well-known GUID
        GUID guid_connect_ex = WSAID_CONNECTEX;
        DWORD bytes;
        WSAIoctl(
            dummy,
            SIO_GET_EXTENSION_FUNCTION_POINTER,
            &guid_connect_ex,
            sizeof(guid_connect_ex),
            &m_connect_ex_ptr,
            sizeof(m_connect_ex_ptr),
            &bytes,
            nullptr,
            nullptr
        );

        // same motion for AcceptEx
        GUID guid_accept_ex = WSAID_ACCEPTEX;
        WSAIoctl(
            dummy,
            SIO_GET_EXTENSION_FUNCTION_POINTER,
            &guid_accept_ex,
            sizeof(guid_accept_ex),
            &m_accept_ex_ptr,
            sizeof(m_accept_ex_ptr),
            &bytes,
            nullptr,
            nullptr
        );

        // the dummy socket was only ever a lookup vehicle, done with it now
        closesocket(dummy);
    }
};

} // namespace io::base::leverage
