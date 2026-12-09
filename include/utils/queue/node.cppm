export module utils_queue_node;

import std;

/** @brief Link + ABA refcount header for the lock-free queue. */
export struct Node
{
    std::atomic<Node*> m_next;
    std::atomic<std::size_t> m_refs;

    /** @brief Builds an unlinked node with a zero refcount. */
    Node() :
        m_next{nullptr},
        m_refs{0}
    {
    }

    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;
    Node(Node&&) = delete;
    Node& operator=(Node&&) = delete;

    /** @brief Non-virtual on purpose; the queue deletes concrete nodes. */
    ~Node() = default;
};
