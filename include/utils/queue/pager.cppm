module;

#include <climits>

export module utils_queue_pager;

import std;
import utils_queue_consts;
import utils_queue_page;
import utils_queue_atomic_list;

export enum class AllocationMode : std::uint8_t
{
    CAN_ALLOC = 0,
    CANNOT_ALLOC = 1
};

/** @brief Circular comparison for unsigned sequence numbers. */
export template<typename T>
inline bool circular_less_than(T lhs, T rhs)
{
    static_assert(
        std::is_integral_v<T> && !std::is_signed_v<T>,
        "circular_less_than needs unsigned integers"
    );

    constexpr T SHIFT = (sizeof(T) * CHAR_BIT) - 1;
    return static_cast<T>(lhs - rhs) > (static_cast<T>(1) << SHIFT);
}

/** @brief Per-thread FIFO made of fixed-size pages. */
export template<typename T>
class Pager
{
public:
    explicit Pager(AtomicList* recycle_list) :
        m_recycle_list{recycle_list}
    {
    }

    ~Pager()
    {
        while (m_head != nullptr) {
            auto* next = static_cast<Page<T>*>(m_head->m_next.load(std::memory_order_acquire));
            delete m_head;
            m_head = next;
        }
    }

    Pager(const Pager&) = delete;
    Pager& operator=(const Pager&) = delete;
    Pager(Pager&&) = delete;
    Pager& operator=(Pager&&) = delete;

    /** @brief Appends one item, allocating a page when needed. */
    template<AllocationMode Mode>
    bool enqueue(const T& item)
    {
        const auto INDEX = m_writer.load(std::memory_order_relaxed);

        if (m_tail == nullptr || (INDEX & (BLOCK_SIZE - 1)) == 0) {
            if (!add_new_page<Mode>()) {
                return false;
            }
        }

        const auto SLOT = m_writer.fetch_add(1, std::memory_order_acq_rel);
        *(*m_tail)[SLOT & (BLOCK_SIZE - 1)] = item;
        return true;
    }

    /** @brief Appends `count` items; stops on the first failure. */
    template<AllocationMode Mode>
    bool enqueue_bulk(const T* items, std::size_t count)
    {
        for (std::size_t i = 0; i < count; ++i) {
            if (!this->template enqueue<Mode>(items[i])) {
                return false;
            }
        }
        return true;
    }

    /** @brief Pops one item; false when the pager is empty. */
    template<AllocationMode Mode>
    bool dequeue(T& item)
    {
        const auto WRITER = m_writer.load(std::memory_order_acquire);
        const auto READER = m_reader.load(std::memory_order_relaxed);

        if (READER == WRITER || m_head == nullptr) {
            return false;
        }

        const auto INDEX = m_reader.fetch_add(1, std::memory_order_acq_rel);
        if (INDEX >= WRITER) {
            m_reader.fetch_sub(1, std::memory_order_release);
            return false;
        }

        item = std::move(*(*m_head)[INDEX & (BLOCK_SIZE - 1)]);

        if ((INDEX & (BLOCK_SIZE - 1)) == (BLOCK_SIZE - 1)) {
            remove_page<Mode>();
        }

        return true;
    }

    /** @brief Pops up to `max` items; returns how many landed in `items`. */
    template<AllocationMode Mode>
    std::size_t dequeue_bulk(T* items, std::size_t max)
    {
        std::size_t count = 0;
        while (count < max && this->template dequeue<Mode>(items[count])) {
            ++count;
        }
        return count;
    }

    /** @brief Approximate number of queued items. */
    [[nodiscard]] std::size_t size() const noexcept
    {
        const auto WRITER = m_writer.load(std::memory_order_acquire);
        const auto READER = m_reader.load(std::memory_order_acquire);
        return WRITER >= READER ? WRITER - READER : 0;
    }

private:
    /** @brief Recycles or allocates a page and links it as the new tail. */
    template<AllocationMode Mode>
    bool add_new_page()
    {
        auto* page = recycle_page();
        const bool FIRST_PAGE = m_writer.load(std::memory_order_relaxed) == 0;

        if (page == nullptr && (Mode == AllocationMode::CAN_ALLOC || FIRST_PAGE)) {
            page = new Page<T>{};
        }

        if (page == nullptr) {
            return false;
        }

        page->m_next.store(nullptr, std::memory_order_relaxed);
        page->reset_empty();

        if (m_tail != nullptr) {
            m_tail->m_next.store(page, std::memory_order_release);
        } else {
            m_head = page;
        }

        m_tail = page;
        return true;
    }

    /** @brief Pops a page from the recycle list, if any. */
    Page<T>* recycle_page() noexcept
    {
        if (m_recycle_list == nullptr) {
            return nullptr;
        }
        return static_cast<Page<T>*>(m_recycle_list->try_get());
    }

    /** @brief Retires the head page after its last slot was read. */
    template<AllocationMode Mode>
    void remove_page()
    {
        if (m_head == nullptr) {
            return;
        }

        auto* old_page = m_head;
        m_head = static_cast<Page<T>*>(old_page->m_next.load(std::memory_order_acquire));

        if (m_tail == old_page) {
            m_tail = nullptr;
        }

        old_page->m_next.store(nullptr, std::memory_order_relaxed);
        old_page->reset_empty();

        if (m_recycle_list != nullptr) {
            m_recycle_list->add(old_page);
        } else {
            delete old_page;
        }
    }

    AtomicList* m_recycle_list{nullptr};
    Page<T>* m_head{nullptr};
    Page<T>* m_tail{nullptr};
    std::atomic<std::size_t> m_reader{0};
    std::atomic<std::size_t> m_writer{0};
};
