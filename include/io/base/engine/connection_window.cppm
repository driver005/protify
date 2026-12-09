export module io_base_engine:connection_window;

import std;

export namespace io::base::engine {

/** @brief Zero-copy sliding window over one slab slot. */
class ConnectionWindow
{
public:
    /**
     * @brief Binds the window to a slab slot.
     * @param backing full slot storage.
     */
    explicit ConnectionWindow(std::span<std::byte> backing) noexcept :
        m_backing{backing}
    {
    }

    /**
     * @brief Returns the bytes after the active region.
     * @return writable tail.
     */
    [[nodiscard]] std::span<std::byte> writable_range() noexcept
    {
        const auto used =
            static_cast<std::size_t>(m_active.data() - m_backing.data()) + m_active.size();
        return m_backing.subspan(used);
    }

    /**
     * @brief Extends the active region after a read.
     * @param bytes_read bytes read, clamped.
     */
    void commit_read(std::size_t bytes_read) noexcept
    {
        const auto start = static_cast<std::size_t>(m_active.data() - m_backing.data());
        const auto clamped = std::min(bytes_read, m_backing.size() - start);
        m_active = m_backing.subspan(start, m_active.size() + clamped);
    }

    /**
     * @brief Drops consumed bytes from the front.
     * @param bytes bytes to drop, clamped.
     */
    void consume(std::size_t bytes) noexcept
    {
        const auto clamped = std::min(bytes, m_active.size());
        m_active = m_active.subspan(clamped);
        if (m_active.empty()) {
            m_active = m_backing.first(0);
        }
    }

    /** @brief Moves the active region back to offset zero. */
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

    /**
     * @brief Returns the writable tail size.
     * @return bytes available to write.
     */
    [[nodiscard]] std::size_t available_tail() const noexcept
    {
        return writable_range_size();
    }

    /** @brief Returns the unread active region. */
    [[nodiscard]] std::span<const std::byte> pending_range() const noexcept
    {
        return m_active;
    }

    /** @brief Returns the full backing slot. */
    [[nodiscard]] std::span<std::byte> backing_range() const noexcept
    {
        return m_backing;
    }

private:
    /**
     * @brief Computes the writable tail size.
     * @return bytes after the active region.
     */
    [[nodiscard]] std::size_t writable_range_size() const noexcept
    {
        const auto used =
            static_cast<std::size_t>(m_active.data() - m_backing.data()) + m_active.size();
        return m_backing.size() - used;
    }

    std::span<std::byte> m_backing{};
    std::span<std::byte> m_active{};
};

} // namespace io::base::engine
