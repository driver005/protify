module;

#include <cerrno>

export module io_base_engine:socket_backend;

import std;
import :types;
import :completion_queue;
import :sonic;

export namespace io::base::engine {

/**
 * @brief Adapts the kissnet-derived Socket onto the engine's AsyncSocketBackend contract.
 *
 * Ownership stays with the caller: this wrapper only holds references to the socket and to the
 * completion queue the socket's async callbacks publish into.
 */
template<socket::Protocol P>
class SocketBackend
{
public:
    SocketBackend(socket::Socket<P>& socket, CompletionQueue& queue) noexcept :
        m_socket{socket},
        m_queue{queue}
    {
    }

    SocketBackend(const SocketBackend&) = delete;
    SocketBackend& operator=(const SocketBackend&) = delete;
    SocketBackend(SocketBackend&&) noexcept = default;
    SocketBackend& operator=(SocketBackend&&) noexcept = default;

    ~SocketBackend() = default;

    [[nodiscard]] IoResult<void> submit_recv(
        std::span<std::byte> buffer,
        std::uint64_t user_data
    )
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
            [&queue, user_data](std::size_t bytes, const socket::SocketStatus& status)
            {
                queue.push(IoCompletion{user_data, to_result(bytes, status)});
            }
        );
        return {};
    }

    [[nodiscard]] IoResult<void> submit_send(
        std::span<const std::byte> buffer,
        std::uint64_t user_data
    )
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
            [&queue, user_data](std::size_t bytes, const socket::SocketStatus& status)
            {
                queue.push(IoCompletion{user_data, to_result(bytes, status)});
            }
        );
        return {};
    }

    void close() noexcept
    {
        m_socket.get().sync_close();
    }

    [[nodiscard]] bool is_open() const noexcept
    {
        return m_socket.get().is_valid();
    }

    [[nodiscard]] socket::Socket<P>& native_socket() noexcept
    {
        return m_socket.get();
    }

private:
    [[nodiscard]] static std::int32_t to_result(
        std::size_t bytes,
        const socket::SocketStatus& status
    ) noexcept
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
