export module io_buffering:node_view;

import std;
import :node;

export namespace io::buffering {

class NodeView
{
public:
    /**
     * @brief Slices `[start, start + length)` of `node` and acquires a reference.
     * @param node buffer node this view slices into.
     * @param start starting byte offset within `node`.
     * @param length bytes this view covers.
     * @param next next view in the chain, if any.
     */
    explicit NodeView(
        BufferNode* node,
        std::size_t start,
        std::size_t length,
        NodeView* next = nullptr
    ) :
        m_node{node},
        m_start{start},
        m_length{length},
        m_next{next}
    {
        node->acquire();
    }

    /** @brief Releases the wrapped node's reference. */
    ~NodeView()
    {
        m_node->release();
    }

    /** @brief Deleted; views share a node reference, never copy it. */
    NodeView(const NodeView&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    NodeView& operator=(const NodeView&) = delete;

    /**
     * @brief Steals every field without touching the ref count.
     * @param other view moved from, reset to empty.
     */
    NodeView(NodeView&& other) noexcept :
        m_node{other.m_node},
        m_start{other.m_start},
        m_length{other.m_length},
        m_next{other.m_next}
    {
        other.m_node = nullptr;
        other.m_start = 0;
        other.m_length = 0;
        other.m_next = nullptr;
    }

    /**
     * @brief Move-assign with the same steal-don't-churn approach.
     * @param other view moved from, reset to empty.
     * @return `*this`.
     */
    NodeView& operator=(NodeView&& other) noexcept
    {
        // Self-assignment guard, then steal every field outright and reset other to the empty
        // state — no ref-count churn on a move.
        if (this != &other) {
            m_node = other.m_node;
            m_start = other.m_start;
            m_length = other.m_length;
            m_next = other.m_next;

            other.m_node = nullptr;
            other.m_start = 0;
            other.m_length = 0;
            other.m_next = nullptr;
        }
        return *this;
    }

    /**
     * @brief Indexes this view's slice, not the underlying node.
     * @warning Unchecked against `m_length`; out-of-range reads neighbouring bytes.
     * @param index offset within the slice.
     * @return byte at `m_start + index`.
     */
    [[nodiscard]] std::byte& operator[](std::size_t index) noexcept
    {
        return (*m_node)[m_start + index];
    } // FIXME(clang-tidy): unchecked operator[], consider .at()

    /** @brief Bumps the wrapped node's ref count. */
    void acquire() noexcept
    {
        m_node->acquire();
    }

    /** @brief Drops the node's ref count; the node dies at zero. */
    void release() noexcept
    {
        m_node->release();
    }

    /**
     * @brief Links this view to the next one; no atomics here.
     * @param next view to link to.
     */
    void set_next(NodeView* next) noexcept
    {
        m_next = next;
    }

    /**
     * @brief Returns the next view.
     * @return next view, or null at the tail.
     */
    [[nodiscard]] NodeView* get_next() const noexcept
    {
        return m_next;
    }

    /** @brief Returns the wrapped node. */
    [[nodiscard]] BufferNode* get_node() const noexcept
    {
        return m_node;
    }

    /**
     * @brief Returns the slice length.
     * @return bytes covered.
     */
    [[nodiscard]] const std::size_t& get_length() const noexcept
    {
        return m_length;
    }

    /** @brief Mutable slice length, resizable in place. */
    std::size_t& get_length() noexcept
    {
        return m_length;
    }

    /** @brief Returns the slice start offset. */
    [[nodiscard]] const std::size_t& get_start() const noexcept
    {
        return m_start;
    }

    /** @brief Mutable start offset, shiftable in place. */
    std::size_t& get_start() noexcept
    {
        return m_start;
    }

private:
    BufferNode* m_node;
    std::size_t m_start;
    std::size_t m_length;
    NodeView* m_next;
};

} // namespace io::buffering
