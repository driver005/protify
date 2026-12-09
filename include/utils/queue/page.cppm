export module utils_queue_page;

import std;
import utils_queue_node;
import utils_queue_consts;

/** @brief Fixed-size page; stores BLOCK_SIZE elements inline. */
export template<typename T>
class Page : public Node
{
public:
    Page() = default;

    /** @brief True once every slot has been dequeued. */
    [[nodiscard]] bool is_empty() const noexcept
    {
        if (m_dequeued.load(std::memory_order_relaxed) == BLOCK_SIZE) {
            std::atomic_thread_fence(std::memory_order_acquire);
            return true;
        }
        return false;
    }

    /** @brief Marks one slot consumed; true when the page is now empty. */
    bool set_empty() noexcept
    {
        return m_dequeued.fetch_add(1, std::memory_order_acq_rel) == BLOCK_SIZE - 1;
    }

    /** @brief Marks `count` slots consumed; true when the page is now empty. */
    bool set_many_empty(std::size_t count) noexcept
    {
        return m_dequeued.fetch_add(count, std::memory_order_acq_rel) + count == BLOCK_SIZE;
    }

    /** @brief Marks the whole page consumed in one store. */
    void set_full_empty() noexcept
    {
        m_dequeued.store(BLOCK_SIZE, std::memory_order_relaxed);
    }

    /** @brief Clears the consumed counter for reuse. */
    void reset_empty() noexcept
    {
        m_dequeued.store(0, std::memory_order_relaxed);
    }

    /** @brief Indexes a slot, wrapping with the BLOCK_SIZE mask. */
    [[nodiscard]] T* operator[](std::size_t idx) noexcept
    {
        return &m_elements[idx & (BLOCK_SIZE - 1)];
    }

    /** @brief Const slot access, same wrapping. */
    [[nodiscard]] const T* operator[](std::size_t idx) const noexcept
    {
        return &m_elements[idx & (BLOCK_SIZE - 1)];
    }

private:
    std::array<T, BLOCK_SIZE> m_elements{};
    std::atomic<std::size_t> m_dequeued{0};
};
