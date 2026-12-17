module;

#include <cerrno>

export module io_base_engine:socket_backend;

import std;
import :types;
import :completion_queue;
import :sonic;

export namespace io::base::engine {

/**
 * @brief Adapts the kissnet-derived socket onto the engine's async backend contract.
 * @note Borrows both the socket and the completion queue; the caller keeps ownership.
 */
template<socket::Protocol P>
class SocketBackend
{
public:
    /** @brief Binds to a socket and the queue its completions land in. */
    SocketBackend(socket::Socket<P>& socket, CompletionQueue& queue) noexcept :
        m_socket{socket},
        m_queue{queue}
    {
    }

    /** @brief Deleted; both members are references. */
    SocketBackend(const SocketBackend&) = delete;
    /** @brief Deleted; both members are references. */
    SocketBackend& operator=(const SocketBackend&) = delete;
    /** @brief Defaulted move; copies the two references. */
    SocketBackend(SocketBackend&&) noexcept = default;
    /** @brief Defaulted move-assign; copies the two references. */
    SocketBackend& operator=(SocketBackend&&) noexcept = default;

    /** @brief Trivial destructor; the socket and queue outlive this wrapper. */
    ~SocketBackend() = default;

    /**
     * @brief Starts an async receive into `buffer`, reported via `user_data`.
     * @param buffer destination bytes; must not be empty.
     * @param user_data tag echoed back in the completion.
     * @return nothing, or an error when the buffer is empty or the socket is closed.
     */
    [[nodiscard]] IoResult<void> submit_recv(std::span<std::byte> buffer, std::uint64_t user_data)
    {
        if (buffer.empty()) {
            return std::unexpected{std::make_error_code(std::errc::invalid_argument)};
        }
        if (!is_open()) {
            return std::unexpected{std::make_error_code(std::errc::not_connected)};
        }

        auto& queue = m_queue.get();
        m_socket.get().async_receive(
            buffer.begin(),
            buffer.size(),
            [this, &queue, user_data](std::size_t bytes, const socket::SocketStatus& status)
            {
                queue.push(IoCompletion{user_data, to_result(bytes, status)});
            }
        );
        return {};
    }

    /**
     * @brief Starts an async send of `buffer`, reported via `user_data`.
     * @param buffer bytes to send; an empty buffer completes immediately.
     * @param user_data tag echoed back in the completion.
     * @return nothing, or an error when the socket is closed.
     */
    [[nodiscard]] IoResult<void>
    submit_send(std::span<const std::byte> buffer, std::uint64_t user_data)
    {
        if (buffer.empty()) {
            m_queue.get().push(IoCompletion{user_data, 0});
            return {};
        }
        if (!is_open()) {
            return std::unexpected{std::make_error_code(std::errc::not_connected)};
        }

        auto& queue = m_queue.get();
        m_socket.get().async_send(
            buffer.data(),
            buffer.size(),
            [this, &queue, user_data](std::size_t bytes, const socket::SocketStatus& status)
            {
                queue.push(IoCompletion{user_data, to_result(bytes, status)});
            }
        );
        return {};
    }

    /** @brief Closes the borrowed socket synchronously. */
    void close() noexcept
    {
        m_socket.get().sync_close();
    }

    /** @brief Reports whether the borrowed socket is valid. */
    [[nodiscard]] bool is_open() const noexcept
    {
        return m_socket.get().is_valid();
    }

    /** @brief Returns the borrowed socket. */
    [[nodiscard]] socket::Socket<P>& native_socket() noexcept
    {
        return m_socket.get();
    }

private:
    /**
     * @brief Maps a socket status onto a byte count or negative errno.
     * @param bytes bytes transferred on success.
     * @param status status reported by the socket.
     * @return bytes on success, 0 on clean disconnect, `-errno` otherwise.
     */
    [[nodiscard]] std::int32_t
    to_result(std::size_t bytes, const socket::SocketStatus& status) const noexcept
    {
        if (status.is_valid()) {
            return static_cast<std::int32_t>(bytes);
        }
        if (status.is_cleanly_disconnected()) {
            return 0;
        }
        const int code = status.get_error_code();
        return -(code != 0 ? code : EIO);
    }

    std::reference_wrapper<socket::Socket<P>> m_socket;
    std::reference_wrapper<CompletionQueue> m_queue;
};

} // namespace io::base::engine
