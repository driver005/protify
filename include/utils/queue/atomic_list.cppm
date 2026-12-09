export module utils_queue_atomic_list;

import std;
import utils_queue_node;
import utils_queue_consts;

/** @brief ABA-safe lock-free stack, based on moodycamel's freelist. */
export class AtomicList
{
public:
    /**
     * @brief Pops the head, taking a ref before it can be reclaimed.
     * @return the popped node, or null when empty.
     */
    [[nodiscard]] Node* try_get() noexcept
    {
        auto* head = m_head.load(std::memory_order_acquire);

        while (head != nullptr) {
            auto* prev_head = head;
            auto refs = head->m_refs.load(std::memory_order_relaxed);

            if ((refs & REFS_MASK) == 0 || !head->m_refs.compare_exchange_strong(
                                               refs,
                                               refs + 1,
                                               std::memory_order_acquire,
                                               std::memory_order_relaxed
                                           )) {
                head = m_head.load(std::memory_order_acquire);
                continue;
            }

            auto* next = head->m_next.load(std::memory_order_relaxed);
            if (m_head.compare_exchange_strong(
                    head,
                    next,
                    std::memory_order_acquire,
                    std::memory_order_relaxed
                )) {
                head->m_refs.fetch_sub(2, std::memory_order_release);
                return head;
            }

            refs = prev_head->m_refs.fetch_sub(1, std::memory_order_acq_rel);
            if (refs == SHOULD_BE_ON_LIST + 1) {
                add_internal(prev_head);
            }
        }

        return nullptr;
    }

    /**
     * @brief Pushes a node, or parks it until the last ref drops.
     * @param node node to return to the list.
     */
    void add(Node* node) noexcept
    {
        if (node->m_refs.fetch_add(SHOULD_BE_ON_LIST, std::memory_order_acq_rel) == 0) {
            add_internal(node);
        }
    }

    /** @brief Peeks the raw head; no ownership transfer. */
    [[nodiscard]] Node* get_head() const noexcept
    {
        return m_head.load(std::memory_order_relaxed);
    }

    /** @brief Takes the whole list with one exchange. */
    [[nodiscard]] Node* take_all() noexcept
    {
        return m_head.exchange(nullptr, std::memory_order_acq_rel);
    }

    /** @brief Installs an already-built list head. */
    void adopt(Node* head) noexcept
    {
        m_head.store(head, std::memory_order_release);
    }

private:
    /** @brief CAS-pushes `node`; retries while the refcount is still held. */
    void add_internal(Node* node) noexcept
    {
        auto* head = m_head.load(std::memory_order_relaxed);

        while (true) {
            node->m_next.store(head, std::memory_order_relaxed);
            node->m_refs.store(1, std::memory_order_release);

            if (!m_head.compare_exchange_strong(
                    head,
                    node,
                    std::memory_order_release,
                    std::memory_order_relaxed
                )) {
                if (node->m_refs.fetch_add(SHOULD_BE_ON_LIST - 1, std::memory_order_acq_rel) == 1) {
                    continue;
                }
            }

            return;
        }
    }

    std::atomic<Node*> m_head{nullptr};
};
