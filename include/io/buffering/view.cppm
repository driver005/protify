export module io_buffering:view;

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

class BufferView
{
public:
    class Iterator
    {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = std::byte;
        using difference_type = std::ptrdiff_t;
        using pointer = const std::byte*;
        using reference = const std::byte&;

        /** @brief Builds the past-the-end iterator. */
        Iterator() :
            m_node{nullptr},
            m_offset{0}
        {
        }

        /**
         * @brief Builds an iterator over `node` at `offset`.
         * @warning Does not acquire; only copy construction and assignment do.
         * @param node view to iterate.
         * @param offset starting byte within its slice.
         */
        Iterator(NodeView* node, std::size_t offset) :
            m_node{node},
            m_offset{offset}
        {
            if (m_node != nullptr) {
                m_node->acquire();
            }
        }

        /** @brief Destructor; releases only if a copy acquired the node. */
        ~Iterator()
        {
            if (m_node != nullptr) {
                m_node->release();
            }
        };

        /**
         * @brief Copies, acquiring a fresh reference on the node.
         * @param other iterator to copy.
         */
        Iterator(const Iterator& other) :
            m_node(other.m_node),
            m_offset(other.m_offset)
        {
            if (m_node != nullptr) {
                m_node->acquire();
            }
        }

        /**
         * @brief Acquires the new node before releasing the old one.
         * @param other iterator to copy from.
         * @return `*this`, now at `other`'s position.
         */
        Iterator& operator=(const Iterator& other) noexcept
        {
            if (this != &other) {
                // Acquire the incoming node's ref before releasing the current one — same
                // ordering trick as BufferReader::Iterator, dodges dropping the last reference on
                // a self-referential edge case.
                if (other.m_node != nullptr) {
                    other.m_node->acquire();
                }

                m_node = other.m_node;
                m_offset = other.m_offset;

                if (m_node != nullptr) {
                    m_node->release();
                }
            }
            return *this;
        }

        /**
         * @brief Steals the node and offset, no ref-count churn.
         * @param other iterator moved from, reset to empty.
         */
        Iterator(Iterator&& other) noexcept :
            m_node{other.m_node},
            m_offset{other.m_offset}
        {
            other.m_node = nullptr;
            other.m_offset = 0;
        }

        /**
         * @brief Move-assign with the same steal-don't-churn approach.
         * @param other iterator moved from, reset to empty.
         * @return `*this`.
         */
        Iterator& operator=(Iterator&& other) noexcept
        {
            // Self-assignment guard, then just steal other's position and leave it empty.
            if (this != &other) {
                m_node = other.m_node;
                m_offset = other.m_offset;

                other.m_node = nullptr;
                other.m_offset = 0;
            }
            return *this;
        }

        /** @brief Returns the byte under the iterator. */
        reference operator*() const noexcept
        {
            return (*m_node)[m_offset];
        } // FIXME(clang-tidy): unchecked operator[], consider .at()

        /** @brief Returns a pointer to the byte under the iterator. */
        pointer operator->() const noexcept
        {
            return &((*m_node)[m_offset]);
        } // FIXME(clang-tidy): unchecked operator[], consider .at()

        /**
         * @brief Advances a byte, hopping slices and swapping refs as needed.
         * @return `*this`.
         */
        Iterator& operator++() noexcept
        {
            // Already run off the chain — nothing to do.
            if (m_node == nullptr) {
                return *this;
            }

            // Bump the offset; once it runs past this slice's length, hop to the next slice,
            // acquiring the new one before releasing the old to keep a live reference throughout.
            if (++m_offset >= m_node->get_length()) {
                auto* next = m_node->get_next();
                if (next != nullptr) {
                    next->acquire();
                }

                m_node->release();
                m_node = next;
                m_offset = 0;
            }

            return *this;
        }

        /**
         * @brief Postfix step.
         * @return the pre-step copy.
         */
        Iterator operator++(int) noexcept
        {
            Iterator temp = *this;
            ++(*this);
            return temp;
        }

        /**
         * @brief Skips forward `till` bytes across as many slices as needed.
         * @param till bytes to advance.
         * @return `*this`, advanced or parked at the end.
         */
        Iterator& operator+=(std::size_t till) noexcept
        {
            // Chew through slices until `till` bytes are skipped or the chain's exhausted.
            while (till > 0 && (m_node != nullptr)) {
                std::size_t remaining = m_node->get_length() - m_offset;

                if (till < remaining) {
                    // Fits inside the current slice — just nudge the offset.
                    m_offset += till;
                    till = 0;
                } else {
                    // Eats the rest of this slice — hop to the next one.
                    till -= remaining;
                    auto* next = m_node->get_next();
                    if (next != nullptr) {
                        next->acquire();
                    }

                    m_node->release();
                    m_node = next;
                    m_offset = 0;
                }
            }
            return *this;
        }

        /**
         * @brief Compares node and offset.
         * @param other iterator to compare.
         * @return true when both point at the same byte.
         */
        bool operator==(const Iterator& other) const noexcept
        {
            return m_node == other.m_node && m_offset == other.m_offset;
        }

        /**
         * @brief Sentinel check.
         * @return true once the chain is exhausted.
         */
        bool operator==(std::default_sentinel_t /*unused*/) const noexcept
        {
            return m_node == nullptr;
        }

    private:
        NodeView* m_node;
        std::size_t m_offset;
    };

    /** @brief Builds an empty view with no slices. */
    BufferView() = default;

    /** @brief Releases and deletes every slice in the chain. */
    ~BufferView()
    {
        release();
    };

    /** @brief Deleted; chain ownership is never duplicated. */
    BufferView(const BufferView&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    BufferView& operator=(const BufferView&) = delete;

    /**
     * @brief Steals `other`'s chain, leaving it empty.
     * @param other view moved from.
     */
    BufferView(BufferView&& other) noexcept :
        m_head{other.m_head},
        m_tail{other.m_tail},
        m_size{other.m_size}
    {
        other.m_head = nullptr;
        other.m_tail = nullptr;
        other.m_size = 0;
    }

    /**
     * @brief Releases the current chain, then steals `other`'s.
     * @param other view moved from, left empty.
     * @return `*this`.
     */
    BufferView& operator=(BufferView&& other) noexcept
    {
        if (this != &other) {
            // Tear down whatever chain `*this` already owned first — this thing owns its nodes
            // outright, so skipping this would leak the old chain — then steal other's.
            release();
            m_head = other.m_head;
            m_tail = other.m_tail;
            m_size = other.m_size;
            other.m_head = nullptr;
            other.m_tail = nullptr;
            other.m_size = 0;
        }
        return *this;
    }

    /** @brief Iterator at the first byte of the chain. */
    [[nodiscard]] Iterator begin() const noexcept
    {
        return Iterator{get_head(), 0};
    }

    /** @brief The sentinel every iterator compares against. */
    [[nodiscard]] static std::default_sentinel_t end() noexcept
    {
        return std::default_sentinel;
    }

    /** @brief Returns the total bytes across all slices. */
    [[nodiscard]] std::size_t size() const noexcept
    {
        return m_size;
    }

    /** @brief Reports whether the chain has any slices. */
    [[nodiscard]] bool empty() const noexcept
    {
        return get_head() == nullptr;
    }

    /**
     * @brief Appends a built view, acquiring a reference and counting its length.
     * @param node_view view to append; the chain now owns its lifetime.
     */
    void push_back(NodeView* node_view) noexcept
    {
        // Grab the chain's own reference and fold the slice's length into the running total.
        node_view->acquire();
        m_size += node_view->get_length();

        // Link onto the existing tail, or become the head/tail both if this is the first slice.
        if (m_tail != nullptr) {
            m_tail->set_next(node_view);
            m_tail = node_view;
        } else {
            m_head = node_view;
            m_tail = m_head;
        }
    }

    /**
     * @brief Slices a node and appends the freshly allocated view.
     * @param node buffer node to slice.
     * @param start starting byte offset within `node`.
     * @param length bytes the new slice covers.
     */
    // FIXME(clang-tidy): bugprone-unhandled-exception-at-new — noexcept push_back() would
    // terminate on bad_alloc; this whole buffering subsystem has no error-return channel (every
    // push_back()/acquire() across reader/view/writer is noexcept, raw-pointer,
    // terminate-on-OOM by convention) — leaving as-is rather than inventing one locally.
    void push_back(BufferNode* node, std::size_t start, std::size_t length) noexcept
    {
        // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
        push_back(new NodeView{node, start, length});
    }

    /**
     * @brief Deletes every view in the chain, each dropping its node reference.
     * @note Unlike `BufferReader::release()`, this owns and frees its views.
     */
    void release() noexcept
    {
        // Grab the next pointer before deleting `current` — reading m_next off a deleted node
        // would be straight cooked UB. Unlike BufferReader::release(), this actually owns and
        // frees the nodes, not just their references.
        NodeView* current = m_head;
        while (current != nullptr) {
            NodeView* next = current->get_next();
            // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
            delete current;
            current = next;
        }
        m_head = nullptr;
        m_tail = nullptr;
        m_size = 0;
    }

    /** @brief Returns the chain head, or null when empty. */
    [[nodiscard]] NodeView* get_head() const noexcept
    {
        return m_head;
    }

    /** @brief Returns the chain tail, or null when empty. */
    [[nodiscard]] NodeView* get_tail() const noexcept
    {
        return m_tail;
    }

private:
    NodeView* m_head{nullptr};
    NodeView* m_tail{nullptr};
    std::size_t m_size{0};
};

} // namespace io::buffering
