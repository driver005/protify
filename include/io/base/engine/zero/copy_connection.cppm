export module io_base_engine:zero_copy_connection;

import std;
import :types;
import io_buffering;
import :connection_window;
import :backend;

export namespace io::base::engine {

using ::io::buffering::SlabPool;

template<AsyncSocketBackend Backend>
class ZeroCopyConnection
{
public:
    ZeroCopyConnection(
        Backend socket,
        SlabPool& pool,
        std::span<std::byte> slot,
        std::uint64_t id
    ) noexcept :
        m_socket{std::move(socket)},
        m_pool{&pool},
        m_window{slot},
        m_id{id}
    {
    }

    ZeroCopyConnection(const ZeroCopyConnection&) = delete;
    ZeroCopyConnection& operator=(const ZeroCopyConnection&) = delete;

    ZeroCopyConnection(ZeroCopyConnection&& other) noexcept :
        m_socket{std::move(other.m_socket)},
        m_pool{std::exchange(other.m_pool, nullptr)},
        m_window{other.m_window},
        m_id{other.m_id}
    {
    }

    ~ZeroCopyConnection()
    {
        release_resources();
    }

    [[nodiscard]] IoResult<void> arm_read()
    {
        auto writable = m_window.writable_range();
        if (writable.empty()) {
            m_window.compact();
            writable = m_window.writable_range();
            if (writable.empty()) {
                return std::unexpected{std::make_error_code(std::errc::no_buffer_space)};
            }
        }
        return m_socket.submit_recv(writable, m_id);
    }

    void on_read_completed(std::size_t bytes_read) noexcept
    {
        m_window.commit_read(bytes_read);
    }

    [[nodiscard]] std::span<const std::byte> readable_bytes() const noexcept
    {
        return m_window.pending_range();
    }

    void consume_bytes(std::size_t count) noexcept
    {
        m_window.consume(count);
    }

    [[nodiscard]] IoResult<void> send_range(std::span<const std::byte> bytes)
    {
        return m_socket.submit_send(bytes, m_id);
    }

    void release_resources() noexcept
    {
        m_socket.close();
        if (m_pool != nullptr) {
            m_pool->release(m_window.backing_range());
            m_pool = nullptr;
        }
    }

    [[nodiscard]] std::uint64_t id() const noexcept
    {
        return m_id;
    }

    [[nodiscard]] bool is_active() const noexcept
    {
        return m_socket.is_open();
    }

private:
    Backend m_socket;
    SlabPool* m_pool{nullptr};
    ConnectionWindow m_window;
    std::uint64_t m_id{0};
};

} // namespace io::base::engine
