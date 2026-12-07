export module io_base_engine:connection_window;

import std;

export namespace io::base::engine {

/** @brief Zero-copy sliding window over one slab slot. */
class ConnectionWindow
{
public:
    explicit ConnectionWindow(std::span<std::byte> backing) noexcept :
        m_backing{backing}
    {
    }

    [[nodiscard]] std::span<std::byte> writable_range() noexcept
    {
        const auto used = static_cast<std::size_t>(m_active.data() - m_backing.data()) +
                          m_active.size();
        return m_backing.subspan(used);
    }

    void commit_read(std::size_t bytes_read) noexcept
    {
        const auto start = static_cast<std::size_t>(m_active.data() - m_backing.data());
        const auto clamped = std::min(bytes_read, m_backing.size() - start);
        m_active = m_backing.subspan(start, m_active.size() + clamped);
    }

    void consume(std::size_t bytes) noexcept
    {
        const auto clamped = std::min(bytes, m_active.size());
        m_active = m_active.subspan(clamped);
        if (m_active.empty()) {
            m_active = m_backing.first(0);
        }
    }

    void compact() noexcept
    {
        if (m_active.data() == m_backing.data()) {
            return;
        }
        const auto size = m_active.size();
        if (size > 0) {
            std::ranges::copy(m_active, m_backing.begin());
        }
        m_active = m_backing.first(size);
    }

    [[nodiscard]] std::size_t available_tail() const noexcept
    {
        return writable_range_size();
    }

    [[nodiscard]] std::span<const std::byte> pending_range() const noexcept
    {
        return m_active;
    }

    [[nodiscard]] std::span<std::byte> backing_range() const noexcept
    {
        return m_backing;
    }

private:
    [[nodiscard]] std::size_t writable_range_size() const noexcept
    {
        const auto used = static_cast<std::size_t>(m_active.data() - m_backing.data()) +
                          m_active.size();
        return m_backing.size() - used;
    }

    std::span<std::byte> m_backing{};
    std::span<std::byte> m_active{};
};

} // namespace io::base::engine
