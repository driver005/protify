module;
#include <cassert>
export module io_buffering:node_reader;

import std;
import :node;
import :deleter;
import :view;

export namespace io::buffering {

class NodeReader
{
public:
    /**
     * @brief Wraps `node`, acquiring a reference, and links `next`.
     * @param node buffer node to wrap and acquire.
     * @param next next reader in the chain, if any.
     */
    explicit NodeReader(BufferNode* node, NodeReader* next = nullptr) :
        m_node{node},
        m_next{next}
    {
        node->acquire();
    }

    /** @brief Releases the wrapped node's reference; the RAII half of the ctor. */
    ~NodeReader()
    {
        get_node()->release();
    }

    /** @brief Deleted; the node reference is never duplicated. */
    NodeReader(const NodeReader&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    NodeReader& operator=(const NodeReader&) = delete;

    /**
     * @brief Steals node and next-pointer, no extra ref churn.
     * @param other reader moved from, left null.
     */
    NodeReader(NodeReader&& other) noexcept :
        m_node{other.m_node},
        m_next{other.m_next.load(std::memory_order_relaxed)}
    {
        other.m_node = nullptr;
        other.m_next = nullptr;
    }

    /**
     * @brief Move-assign with the same steal-don't-churn approach.
     * @param other reader moved from, left null.
     * @return `*this`.
     */
    NodeReader& operator=(NodeReader&& other) noexcept
    {
        // Self-assignment guard first, then steal other's node/next and leave it pointing at
        // nothing — no acquire/release churn needed since ownership just moves over.
        if (this != &other) {
            m_node = other.m_node;
            m_next.store(other.m_next.load(std::memory_order_relaxed), std::memory_order_relaxed);

            other.m_node = nullptr;
            other.m_next = nullptr;
        }
        return *this;
    }

    /**
     * @brief Indexes straight into the wrapped node.
     * @warning Unchecked, just like `BufferNode::operator[]`.
     * @param index byte offset to grab.
     * @return mutable reference to that byte.
     */
    [[nodiscard]] std::byte& operator[](std::size_t index) noexcept
    {
        return (*m_node)[index];
    } // FIXME(clang-tidy): unchecked operator[], consider .at()

    /**
     * @brief Links the next reader, stored with release ordering.
     * @param node reader to link to.
     */
    void set_next(NodeReader* node) noexcept
    {
        m_next.store(node, std::memory_order_release);
    }

    /**
     * @brief Bumps the node's written count, forwarded to `BufferNode`.
     * @param size bytes to add.
     */
    void expand_written(std::size_t size) const noexcept
    {
        get_node()->expand_written(size);
    }

    /** @brief Bumps the node's ref count; pair it with a `release()`. */
    void acquire() const noexcept
    {
        get_node()->acquire();
    }

    /** @brief Drops the node's ref count; the node dies at zero. */
    void release() const noexcept
    {
        get_node()->release();
    }

    /** @brief Returns the node's raw data pointer. */
    [[nodiscard]] std::byte* get_data() const noexcept
    {
        return get_node()->get_data();
    }

    /**
     * @brief Returns the next reader.
     * @return next reader, or null at the tail.
     */
    [[nodiscard]] NodeReader* get_next() const noexcept
    {
        return m_next.load(std::memory_order_acquire);
    }

    /** @brief Returns the wrapped node. */
    [[nodiscard]] BufferNode* get_node() const noexcept
    {
        return m_node;
    }

    /** @brief Returns the node's written byte count. */
    [[nodiscard]] std::size_t get_written() const noexcept
    {
        return get_node()->get_written();
    }

    /** @brief Returns the node's unwritten capacity. */
    [[nodiscard]] std::size_t get_remaining() const noexcept
    {
        return get_node()->get_remaining();
    }

    /** @brief Returns the node's total capacity. */
    [[nodiscard]] std::size_t get_limit() const noexcept
    {
        return get_node()->get_limit();
    }

private:
    BufferNode* m_node;
    std::atomic<NodeReader*> m_next;
};
} // namespace io::buffering
