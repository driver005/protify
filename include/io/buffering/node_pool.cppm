export module io_buffering:node_pool;

import std;
import :slab_pool;

export namespace io::buffering {

/** @brief Size-class slab pool backing BufferNode allocations. */
class NodePool
{
public:
    /** @brief Builds one slab pool per size class; owned or injected by callers. */
    NodePool()
    {
        m_buckets.push_back(std::make_unique<SlabPool>(1'024, 128));
        m_buckets.push_back(std::make_unique<SlabPool>(4'096, 128));
        m_buckets.push_back(std::make_unique<SlabPool>(16'384, 64));
        m_buckets.push_back(std::make_unique<SlabPool>(65'536, 32));
        m_buckets.push_back(std::make_unique<SlabPool>(262'144, 8));
    }

    NodePool(const NodePool&) = delete;
    NodePool& operator=(const NodePool&) = delete;

    [[nodiscard]] std::optional<std::span<std::byte>> acquire(std::size_t size) noexcept
    {
        std::lock_guard lock{m_mutex};
        for (auto& bucket: m_buckets) {
            if (bucket->slot_size() < size) {
                continue;
            }
            if (auto slot = bucket->acquire(); slot) {
                return slot;
            }
        }
        return std::nullopt;
    }

    void release(std::span<const std::byte> slot) noexcept
    {
        std::lock_guard lock{m_mutex};
        for (auto& bucket: m_buckets) {
            if (bucket->slot_size() == slot.size()) {
                bucket->release(slot);
                return;
            }
        }
    }

private:
    std::mutex m_mutex{};
    std::vector<std::unique_ptr<SlabPool>> m_buckets{};
};
} // namespace io::buffering
