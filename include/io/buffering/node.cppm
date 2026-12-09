export module io_buffering:node;

import std;
import :slab_pool;

export namespace io::buffering {


/** @brief Size-class slab pool backing BufferNode allocations. */
class NodePool
{
public:
    static NodePool& instance()
    {
        static NodePool pool;
        return pool;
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
    /** @brief Builds one slab pool per size class. */
    NodePool()
    {
        m_buckets.push_back(std::make_unique<SlabPool>(1'024, 128));
        m_buckets.push_back(std::make_unique<SlabPool>(4'096, 128));
        m_buckets.push_back(std::make_unique<SlabPool>(16'384, 64));
        m_buckets.push_back(std::make_unique<SlabPool>(65'536, 32));
        m_buckets.push_back(std::make_unique<SlabPool>(262'144, 8));
    }

    std::mutex m_mutex{};
    std::vector<std::unique_ptr<SlabPool>> m_buckets{};
};

class BufferNode
{
public:
    /**
     * @brief Allocates `size` heap bytes; nothing is written yet.
     * @param size bytes to allocate.
     */
    explicit BufferNode(std::size_t size) :
        m_limit{size},
        m_written{0},
        m_refs{0}
    {
        auto acquired = NodePool::instance().acquire(size);
        if (acquired) {
            auto* pool = &NodePool::instance();
            auto slot = *acquired;
            m_slot = slot;
            m_data = decltype(m_data){
                slot.data(),
                [pool, slot](std::byte*)
                {
                    pool->release(slot);
                }
            };
        } else {
            m_data = decltype(m_data){new std::byte[size], std::default_delete<std::byte[]>()};
        }
    }

    /**
     * @brief Wraps externally owned bytes without taking ownership.
     * @param data borrowed bytes, never freed here.
     * @param size bytes considered already written.
     */
    explicit BufferNode(std::byte* data, std::size_t size) :
        m_data{data, [](std::byte*) { /* no-op */ }},
        m_limit{size},
        m_written{size},
        m_refs{0}
    {
    }

    /**
     * @brief Adopts a moved-in vector's buffer, no copy.
     * @param bytes vector whose buffer this node takes.
     */
    explicit BufferNode(std::vector<std::byte>&& bytes) :
        BufferNode{bytes.size()}
    {
        std::ranges::copy(bytes, m_data.get());
        m_written.store(m_limit, std::memory_order_relaxed);
    }

    /**
     * @brief Copies a forward range in, byte by byte.
     * @tparam R forward byte range.
     * @param range source bytes.
     */
    template<std::ranges::forward_range R>
    BufferNode(std::from_range_t /*unused*/, R&& range) :
        BufferNode{static_cast<std::size_t>(std::ranges::distance(range))}
    {
        // Buffer's already sized right via the delegating ctor above — just walk the range and
        // push each byte in, one at a time. No batching trick, straight copy.
        for (auto byte: std::forward<R>(range)) {
            push_back(byte);
        }
    }

    /** @brief Default destructor; the stashed deleter does the cleanup. */
    ~BufferNode() = default;

    /** @brief Deleted; nodes are shared, never copied. */
    BufferNode(const BufferNode&) = delete;
    /** @brief Deleted; same reason as the copy ctor. */
    BufferNode& operator=(const BufferNode&) = delete;

    // Custom Move Constructor needed because std::atomic is not trivially movable
    /**
     * @brief Hand-written move; atomics are not trivially movable.
     * @param other node to move from.
     */
    BufferNode(BufferNode&& other) noexcept :
        m_slot{std::move(other.m_slot)},
        m_data{std::move(other.m_data)},
        m_limit{other.m_limit},
        m_written{other.m_written.load(std::memory_order_relaxed)},
        m_refs{other.m_refs.load(std::memory_order_relaxed)}
    {
    }

    /**
     * @brief Move-assign with the same relaxed atomics.
     * @param other node to move from.
     * @return `*this`.
     */
    BufferNode& operator=(BufferNode&& other) noexcept
    {
        // Steal the backing storage and capacity outright, then carry the atomics over with
        // relaxed loads/stores — same no-concurrent-access assumption as the move ctor.
        m_slot = std::move(other.m_slot);
        m_data = std::move(other.m_data);
        m_limit = other.m_limit;
        m_written.store(other.m_written.load(std::memory_order_relaxed), std::memory_order_relaxed);
        m_refs.store(other.m_refs.load(std::memory_order_relaxed), std::memory_order_relaxed);
        return *this;
    }

    /**
     * @brief Appends a range one byte at a time.
     * @tparam R input byte range.
     * @param range bytes to append.
     */
    template<std::ranges::input_range R>
    void append_range(R&& range)
    {
        // Bet — just push every element from the incoming range through push_back(), one at a
        // time.
        for (auto&& element: std::forward<R>(range)) {
            this->push_back(element);
        }
    }

    /**
     * @brief Indexes the raw buffer.
     * @warning Unchecked; out-of-range is UB.
     * @param index byte offset.
     * @return mutable reference to that byte.
     */
    [[nodiscard]] std::byte& operator[](std::size_t index) noexcept
    {
        return m_data.get()[index];
    }

    /**
     * @brief Const indexing of the raw buffer.
     * @warning Unchecked; out-of-range is UB.
     * @param index byte offset.
     * @return read-only reference to that byte.
     */
    [[nodiscard]] const std::byte& operator[](std::size_t index) const noexcept
    {
        return m_data.get()[index];
    }

    /**
     * @brief Start of the buffer.
     * @return pointer to the first byte.
     */
    [[nodiscard]] std::byte* begin() noexcept
    {
        return m_data.get();
    }

    /**
     * @brief End of the capacity, not of the written data.
     * @return one past the last byte.
     */
    [[nodiscard]] std::byte* end() noexcept
    {
        return m_data.get() + m_limit;
    }

    /**
     * @brief Const start of the buffer.
     * @return read-only first byte pointer.
     */
    [[nodiscard]] const std::byte* begin() const noexcept
    {
        return m_data.get();
    }

    /**
     * @brief Const end of the capacity, not of the written data.
     * @return one past the last byte.
     */
    [[nodiscard]] const std::byte* end() const noexcept
    {
        return m_data.get() + m_limit;
    }

    /** @brief Returns the raw backing pointer. */
    [[nodiscard]] std::byte* get_data() const noexcept
    {
        return m_data.get();
    }

    /**
     * @brief Returns the allocated capacity.
     * @return capacity in bytes.
     */
    [[nodiscard]] std::size_t get_limit() const noexcept
    {
        return m_limit;
    }

    /**
     * @brief Returns how many bytes were written.
     * @return written count.
     */
    [[nodiscard]] std::size_t get_written() const noexcept
    {
        return m_written.load(std::memory_order_acquire);
    }

    /**
     * @brief Returns the unwritten capacity.
     * @return `get_limit() - get_written()`.
     */
    [[nodiscard]] std::size_t get_remaining() const noexcept
    {
        return m_limit - get_written();
    }

    /**
     * @brief Writes one byte and bumps the write cursor.
     * @warning No bounds check; overfilling writes past the allocation.
     * @param byte byte to write.
     */
    void push_back(std::byte byte) noexcept
    {
        m_data.get()[m_written.fetch_add(1, std::memory_order_acq_rel)] = byte;
    }

    /**
     * @brief Sets the written count directly.
     * @param size new written count.
     */
    void set_written(std::size_t size) noexcept
    {
        m_written.store(size, std::memory_order_release);
    }

    /**
     * @brief Adds `size` to the written count atomically.
     * @param size bytes to add.
     */
    void expand_written(std::size_t size) noexcept
    {
        m_written.fetch_add(size, std::memory_order_release);
    }

    /** @brief Bumps the ref count; every call needs a matching `release()`. */
    void acquire() noexcept
    {
        m_refs.fetch_add(1, std::memory_order_relaxed);
    }

    /**
     * @brief Drops the ref count and `delete this` at zero.
     * @warning `this` dangles after the last release; touch it no more.
     */
    void release() noexcept
    {
        if (m_refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            delete this;
        }
    }

private:
    std::span<std::byte> m_slot{};
    std::unique_ptr<std::byte[], std::function<void(std::byte*)>> m_data;
    std::size_t m_limit;
    std::atomic<std::size_t> m_written;
    std::atomic<std::size_t> m_refs;
};


} // namespace io::buffering
