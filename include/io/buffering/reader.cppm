module;
#include <cassert>
export module io_buffering:reader;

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

class BufferReader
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
         * @brief Builds an iterator at `offset`, acquiring `node` when non-null.
         * @param node reader to iterate.
         * @param offset starting byte within it.
         */
        Iterator(NodeReader* node, std::size_t offset) :
            m_node{node},
            m_offset{offset}
        {
            if (m_node != nullptr) {
                m_node->acquire();
            }
        }

        /** @brief Releases the held node's reference, if any. */
        ~Iterator()
        {
            if (m_node != nullptr) {
                m_node->release();
            }
        }

        /**
         * @brief Copies, acquiring a fresh node reference.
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
                // Payments matters here — acquire the new node's ref BEFORE releasing the old one.
                // Flip that order and a self-referential edge case could drop the last reference
                // and free the node out from under this same assignment.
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
         * @brief Steals node and offset, no ref churn.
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
            // Self-assignment guard, then just steal other's position outright and leave it
            // empty — no ref-count work needed on a move.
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
         * @brief Advances a byte, hopping nodes and swapping refs when needed.
         * @return `*this`.
         */
        Iterator& operator++() noexcept
        {
            // Already at the end — nothing to advance into.
            if (m_node == nullptr) {
                return *this;
            }

            // Bump the offset; if that runs off the end of what's been written in this node,
            // hop to the next one in the chain — acquire the new node before releasing the old
            // to keep a live reference the whole time.
            if (++m_offset >= m_node->get_written()) {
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
         * @brief Skips forward `till` bytes across as many nodes as needed.
         * @param till bytes to advance.
         * @return `*this`, advanced or parked at the end.
         */
        Iterator& operator+=(std::size_t till) noexcept
        {
            // Keep eating chunks off the chain until `till` bytes are consumed or the chain runs
            // dry.
            while (till > 0 && (m_node != nullptr)) {
                std::size_t remaining = m_node->get_written() - m_offset;

                if (till < remaining) {
                    // Whole skip fits inside the current node — just bump the offset in place.
                    m_offset += till;
                    till = 0;
                } else {
                    // Skip eats the rest of this node — hop to the next one, same
                    // acquire-before-release ordering as operator++().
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
        bool operator==([[maybe_unused]] std::default_sentinel_t sentinel_value) const noexcept
        {
            return m_node == nullptr;
        }

        /** @brief Returns the node this iterator points into. */
        [[nodiscard]] NodeReader* get_node() const noexcept
        {
            return m_node;
        }

        /** @brief Returns the offset within the current node. */
        [[nodiscard]] std::size_t get_offset() const noexcept
        {
            return m_offset;
        }

        /**
         * @brief Returns unread bytes left in the current node.
         * @return bytes, 0 at the end.
         */
        [[nodiscard]] std::size_t chunk_size() const noexcept
        {
            if (m_node == nullptr) {
                return 0;
            }
            return m_node->get_written() - m_offset;
        }

    private:
        NodeReader* m_node;
        std::size_t m_offset;
    };

    /** @brief Builds an empty chain with no nodes. */
    BufferReader() :
        m_head{nullptr},
        m_tail{nullptr},
        m_offset{0},
        m_size{0}
    {
    }

    /** @brief Releases every node still linked into the chain. */
    ~BufferReader()
    {
        release();
    }

    /** @brief Deleted; the chain of refcounted nodes is never copied. */
    BufferReader(const BufferReader&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    BufferReader& operator=(const BufferReader&) = delete;
    /** @brief Deleted; the chain stays put once constructed. */
    BufferReader(BufferReader&&) = delete;
    /** @brief Deleted; same reasoning as the move ctor. */
    BufferReader& operator=(BufferReader&&) = delete;

    /** @brief Iterator at the first unconsumed byte. */
    [[nodiscard]] Iterator begin() const noexcept
    {
        return Iterator{get_head(), m_offset.load(std::memory_order_relaxed)};
    }

    /** @brief The sentinel every iterator compares against. */
    [[nodiscard]] static std::default_sentinel_t end() noexcept
    {
        return std::default_sentinel;
    }

    /** @brief Returns the total unconsumed byte count. */
    [[nodiscard]] std::size_t size() const noexcept
    {
        return m_size.load(std::memory_order_relaxed);
    }

    /**
     * @brief Reports whether anything is left to read.
     * @return true at size zero.
     */
    [[nodiscard]] bool empty() const noexcept
    {
        return m_size.load(std::memory_order_acquire) == 0;
    }

    /**
     * @brief Returns the head reader without consuming, with an extra reference.
     * @warning The caller must `release()` the result; this is not a borrowed peek.
     * @return the head reader, or `std::nullopt` when empty.
     */
    [[nodiscard]] std::optional<NodeReader*> peek() const noexcept
    {
        // Nothing to peek at on an empty chain.
        auto* head = get_head();
        if (head == nullptr) {
            return std::nullopt;
        }
        // Otherwise hand back an extra reference so the head survives whatever the caller does
        // with it, no cap — that's on them to release() when done.
        head->acquire();
        return head;
    }

    /**
     * @brief Returns pointer and length of the first unread chunk.
     * @return `{ptr, size}`, or `{nullptr, 0}` when empty.
     */
    [[nodiscard]] std::pair<const std::byte*, std::size_t> front() const noexcept
    {
        // Nothing to hand back on an empty chain.
        if (empty()) {
            return {nullptr, 0};
        }
        // Otherwise just point at whatever the head iterator's currently sitting on and how much
        // of that chunk is left to read.
        auto it = begin();
        return {&(*it), it.chunk_size()};
    }

    /**
     * @brief Advances the read position, unlinking fully consumed nodes.
     * @warning Single-consumer only; concurrent calls race on `m_offset` and `m_head`.
     * @warning Over-consuming past `size()` used to wrap the unsigned counter.
     * @param bytes bytes to consume from the front.
     */
    void consume(std::size_t bytes) noexcept
    {
        // Clamp first — over-consuming used to wrap the unsigned counter around to a huge value,
        // which made `size()` lie and sent iterators walking off the end of an empty chain.
        const std::size_t AVAILABLE = m_size.load(std::memory_order_relaxed);
        if (bytes > AVAILABLE) {
            bytes = AVAILABLE;
        }

        // Publish the shrink up front — see the doxygen warning, straight up this fires
        // unconditionally before the loop below even checks the chain actually has this much
        // data.
        m_size.fetch_sub(bytes, std::memory_order_relaxed);

        // Walk the chain, eating whole nodes until the remaining `bytes` fit inside one.
        while (bytes > 0) {
            auto* head = get_head();
            if (head == nullptr) {
                break;
            }

            std::size_t offset = m_offset.load(std::memory_order_relaxed);
            std::size_t available = head->get_written() - offset;

            if (bytes < available) {
                // Consume fits entirely inside the current head node — just nudge the offset.
                m_offset.store(offset + bytes, std::memory_order_relaxed);
                break;
            }

            // Head node's fully consumed — unlink it and move on to the next one, clearing the
            // tail too if that was the last node standing.
            bytes -= available;
            auto* next = head->get_next();
            m_head.store(next, std::memory_order_release);
            m_offset.store(0, std::memory_order_relaxed);
            if (next == nullptr) {
                m_tail.store(nullptr, std::memory_order_release);
            }
            // Chain owns the NodeReader object — delete it. ~NodeReader drops the one BufferNode
            // reference it took in its ctor, so DON'T also call release() here (that'd double-drop
            // the BufferNode). Outstanding holders (a writer slot, an iterator) keep their own
            // BufferNode refs, so the underlying bytes survive until they let go.
            // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
            delete head;
        }
    }

    /**
     * @brief Accounts for `bytes` more readable data without touching the chain.
     * @param bytes new bytes to account for.
     */
    void expand(std::size_t bytes) noexcept
    {
        m_size.fetch_add(bytes, std::memory_order_release);
    }

    /**
     * @brief Links a reader onto the tail and adds its written bytes to `size()`.
     * @param node reader to append; the chain takes ownership and deletes it on unlink.
     */
    void push_back(NodeReader* node) noexcept
    {
        // Swap ourselves in as the new tail first — whoever we displaced (if anyone) gets linked
        // to us second. Empty chain means we're the new head too.
        auto* old = m_tail.exchange(node, std::memory_order_acq_rel);
        if (old != nullptr) {
            old->set_next(node);
        } else {
            m_head.store(node, std::memory_order_release);
        }

        // Fold in whatever this node already had written, so size() reflects it immediately.
        expand(node->get_written());
    }

    /**
     * @brief Wraps `node` in a fresh reader and appends that.
     * @param node buffer node to wrap and append.
     * @return the new reader, now owned by the chain.
     */
    NodeReader* push_back(BufferNode* node) noexcept
    {
        // NOLINT(cppcoreguidelines-owning-memory) — would need gsl::owner<> annotation; no GSL
        // dependency in this codebase.
        // FIXME(clang-tidy): bugprone-unhandled-exception-at-new — noexcept push_back() would
        // terminate on bad_alloc; this whole buffering subsystem has no error-return channel
        // (every push_back()/acquire() across reader/view/writer is noexcept, raw-pointer,
        // terminate-on-OOM by convention) — leaving as-is rather than inventing one locally.
        auto* reader = new NodeReader{node}; // NOLINT(cppcoreguidelines-owning-memory)
        push_back(reader);
        return reader;
    }

    /**
     * @brief Steals every node from `other`, leaving it empty.
     * @warning Only `other`'s head may carry a read offset, and only onto an empty chain.
     * @param other reader to drain.
     */
    void splice(BufferReader& other) noexcept
    {
        auto* other_head = other.m_head.exchange(nullptr, std::memory_order_acq_rel);
        if (other_head == nullptr) {
            return;
        }

        auto* other_tail = other.m_tail.exchange(nullptr, std::memory_order_acq_rel);
        std::size_t other_offset = other.m_offset.exchange(0, std::memory_order_relaxed);
        std::size_t other_size = other.m_size.exchange(0, std::memory_order_relaxed);

        auto* old_tail = m_tail.exchange(other_tail, std::memory_order_acq_rel);
        if (old_tail != nullptr) {
            assert(
                other_offset == 0 && "splice: mid-chain offset on non-empty target desyncs size()"
            );
            old_tail->set_next(other_head);
        } else {
            m_head.store(other_head, std::memory_order_release);
            m_offset.store(other_offset, std::memory_order_relaxed);
        }

        m_size.fetch_add(other_size, std::memory_order_release);
    }

    /**
     * @brief Slices up to `length` unread bytes into `view` without advancing.
     * @note Pair it with `consume(length)` once the payload is used.
     * @param[out] view view receiving the slices.
     * @param length bytes to pull into `view`.
     */
    void grow_view(BufferView& view, std::size_t length) const noexcept
    {
        auto* head = get_head();
        std::size_t offset = m_offset.load(std::memory_order_relaxed);

        while (length > 0 && head != nullptr) {
            const std::size_t AVAILABLE = head->get_written() - offset;
            const std::size_t TO_TAKE = std::min(AVAILABLE, length);

            view.push_back(head->get_node(), offset, TO_TAKE);

            length -= TO_TAKE;
            if (TO_TAKE < AVAILABLE) {
                // Sliced only part of this node and ran out of requested length.
                offset += TO_TAKE;
            } else {
                head = head->get_next();
                offset = 0;
            }
        }
    }

    /** @brief Returns the chain head, or null when empty. */
    [[nodiscard]] NodeReader* get_head() const noexcept
    {
        return m_head.load(std::memory_order_acquire);
    }

    /** @brief Returns the chain tail, or null when empty. */
    [[nodiscard]] NodeReader* get_tail() const noexcept
    {
        return m_tail.load(std::memory_order_acquire);
    }

private:
    /**
     * @brief Deletes every reader the chain owns, head to tail.
     * @note Same ownership model as `BufferView::release()`.
     */
    void release() noexcept
    {
        // Grab the next pointer before deleting — the delete runs ~NodeReader and frees `current`
        // outright, so reading m_next off it after the fact would be a use-after-free.
        auto* current = m_head.load(std::memory_order_acquire);
        while (current != nullptr) {
            auto* next = current->get_next();
            // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
            delete current;
            current = next;
        }
    }

    std::atomic<NodeReader*> m_head;
    std::atomic<NodeReader*> m_tail;
    std::atomic<std::size_t> m_offset;
    std::atomic<std::size_t> m_size;
};

class AdvanceReaderAdaptor : public std::ranges::range_adaptor_closure<AdvanceReaderAdaptor>
{
public:
    /**
     * @brief Binds a reader and a byte count to consume when invoked.
     * @param view reader to consume from.
     * @param count bytes to consume.
     */
    explicit constexpr AdvanceReaderAdaptor(BufferReader& view, std::size_t count) :
        m_view{view},
        m_count{count}
    {
    }

    /**
     * @brief Consumes `m_count` bytes, then passes `result` through untouched.
     * @tparam T type flowing through the pipe.
     * @param result value forwarded through unchanged.
     * @return `result`, forwarded; only the consume side effect matters.
     */
    template<typename T>
    T operator()(T&& result) const
    {
        m_view.get().consume(m_count);
        return std::forward<T>(result);
    }

    std::reference_wrapper<BufferReader> m_view;
    std::size_t m_count;
};

}; // namespace io::buffering
