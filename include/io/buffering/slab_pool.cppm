export module io_buffering:slab_pool;

import std;

export namespace io::buffering {

/** @brief Fixed-size slab allocator with validated release. */
class SlabPool
{
public:
    /**
     * @brief Pre-splits storage into `slot_count` slots of `slot_bytes` each.
     * @param slot_bytes bytes per slot; must be nonzero.
     * @param slot_count number of slots; must be nonzero.
     * @throws std::invalid_argument if either size is zero.
     */
    SlabPool(std::size_t slot_bytes, std::size_t slot_count) :
        m_slot_bytes{slot_bytes},
        m_storage(slot_bytes * slot_count),
        m_in_use(slot_count, false)
    {
        if (slot_bytes == 0 || slot_count == 0) {
            throw std::invalid_argument("SlabPool requires non-zero sizes");
        }
        m_free.reserve(slot_count);
        for (std::size_t i = slot_count; i > 0; --i) {
            m_free.push_back(i - 1);
        }
    }

    SlabPool(const SlabPool&) = delete;
    SlabPool& operator=(const SlabPool&) = delete;

    SlabPool(SlabPool&& other) noexcept :
        m_slot_bytes{other.m_slot_bytes},
        m_storage{std::move(other.m_storage)},
        m_free{std::move(other.m_free)},
        m_in_use{std::move(other.m_in_use)}
    {
        other.m_slot_bytes = 0;
        other.m_free.clear();
        other.m_in_use.clear();
    }

    SlabPool& operator=(SlabPool&& other) noexcept
    {
        if (this != &other) {
            m_slot_bytes = other.m_slot_bytes;
            m_storage = std::move(other.m_storage);
            m_free = std::move(other.m_free);
            m_in_use = std::move(other.m_in_use);
            other.m_slot_bytes = 0;
            other.m_free.clear();
            other.m_in_use.clear();
        }
        return *this;
    }

    /**
     * @brief Takes a free slot.
     * @return the slot, or `std::nullopt` when the pool is exhausted.
     */
    [[nodiscard]] std::optional<std::span<std::byte>> acquire() noexcept
    {
        if (m_free.empty()) {
            return std::nullopt;
        }
        const std::size_t index = m_free.back();
        m_free.pop_back();
        m_in_use[index] = true;
        return std::span<std::byte>{m_storage}.subspan(index * m_slot_bytes, m_slot_bytes);
    }

    /**
     * @brief Returns a slot to the pool, ignoring foreign or stale spans.
     * @param slot span previously handed out by `acquire()`.
     */
    void release(std::span<const std::byte> slot) noexcept
    {
        if (m_storage.empty() || slot.data() == nullptr) {
            return;
        }
        const auto* begin = m_storage.data();
        const auto* end = begin + m_storage.size();
        if (std::less<const std::byte*>{}(slot.data(), begin) ||
            !std::less<const std::byte*>{}(slot.data(), end)) {
            return;
        }
        const auto offset = static_cast<std::size_t>(slot.data() - begin);
        if (offset % m_slot_bytes != 0 || slot.size() != m_slot_bytes) {
            return;
        }
        const std::size_t index = offset / m_slot_bytes;
        if (index >= m_in_use.size() || !m_in_use[index]) {
            return;
        }
        m_in_use[index] = false;
        m_free.push_back(index);
    }

    /** @brief Returns the slot size in bytes. */
    [[nodiscard]] std::size_t slot_size() const noexcept
    {
        return m_slot_bytes;
    }

    /** @brief Returns the number of free slots. */
    [[nodiscard]] std::size_t available_slots() const noexcept
    {
        return m_free.size();
    }

private:
    std::size_t m_slot_bytes{0};
    std::vector<std::byte> m_storage{};
    std::vector<std::size_t> m_free{};
    std::vector<bool> m_in_use{};
};

} // namespace io::buffering
