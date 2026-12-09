export module io_buffering:writer;

import std;
import :node;
import :reader;

export namespace io::buffering {

class BufferWriter
{
public:
    /**
     * @brief Sets the predicted chunk-size bounds.
     * @param min_size smallest chunk this writer will predict.
     * @param max_size largest chunk this writer will predict.
     */
    explicit BufferWriter(
        std::size_t min_size = 8ULL * 1'024ULL,
        std::size_t max_size = 64ULL * 1'024ULL
    ) :
        m_min_size{min_size},
        m_max_size{max_size},
        m_current_size{min_size}
    {
    }

    /** @brief Default destructor; the reader member cleans itself up. */
    ~BufferWriter() = default;

    /** @brief Deleted; the writer owns a live buffer chain. */
    BufferWriter(const BufferWriter&) = delete;
    /** @brief Deleted; same reasoning as the copy ctor. */
    BufferWriter& operator=(const BufferWriter&) = delete;
    /** @brief Deleted; the writer is not movable. */
    BufferWriter(BufferWriter&&) = delete;
    /** @brief Deleted; same reasoning as the move ctor. */
    BufferWriter& operator=(BufferWriter&&) = delete;

    /**
     * @brief Returns a writable slot holding an acquired reference.
     * @note Pair it with `notify_read()` or `release()`; dropping it leaks the ref.
     * @return slot with room to write.
     */
    [[nodiscard]] NodeReader* acquire() noexcept
    {
        auto* tail = m_view.get_tail();

        // No tail yet, or the current one's full — allocate a fresh node sized at the current
        // prediction and append it.
        if ((tail == nullptr) || tail->get_remaining() == 0) {
            // FIXME(clang-tidy): cppcoreguidelines-owning-memory — would need
            // gsl::owner<BufferNode *>, but this codebase has no GSL dependency; not a
            // mechanical fix.
            // FIXME(clang-tidy): bugprone-unhandled-exception-at-new — noexcept acquire() would
            // terminate on bad_alloc; this whole buffering subsystem has no error-return channel
            // (every push_back()/acquire() across reader/view/writer is noexcept, raw-pointer,
            // terminate-on-OOM by convention) — leaving as-is rather than inventing one locally.
            auto* node = m_view.push_back(
                new BufferNode{m_current_size}
            ); // NOLINT(cppcoreguidelines-owning-memory)
            // The chain owns the NodeReader (freed on unlink) and holds the BufferNode ref its
            // ctor took. Take a SECOND BufferNode ref for the slot handed back — notify_read()/
            // release() drops exactly this one, leaving the chain's stake intact until consume().
            node->acquire();
            return node;
        }

        // Otherwise the tail's still got room — just bump its ref and reuse it. Same deal: this is
        // the caller's slot reference, dropped by notify_read()/release(); the chain keeps its own.
        tail->acquire();
        return tail;
    }

    /**
     * @brief Appends an already-built node, bypassing `acquire()`.
     * @param node node moved in and appended.
     */
    void push(BufferNode node) noexcept
    {
        // FIXME(clang-tidy): cppcoreguidelines-owning-memory — would need
        // gsl::owner<BufferNode *>, but this codebase has no GSL dependency; not a mechanical
        // fix.
        // FIXME(clang-tidy): bugprone-unhandled-exception-at-new — noexcept push() would
        // terminate on bad_alloc; same no-error-channel reasoning as acquire() above — leaving
        // as-is rather than inventing one locally.
        auto* owned_node =
            new BufferNode{std::move(node)}; // NOLINT(cppcoreguidelines-owning-memory)
        m_view.push_back(owned_node);
    }

    /**
     * @brief Records bytes written and releases the slot's reference.
     * @note No-ops on a null `node`.
     * @param node slot previously returned by `acquire()`.
     * @param bytes_read bytes actually written into it.
     */
    void notify_read(NodeReader* node, std::size_t bytes_read) noexcept
    {
        // Safe no-op if acquire() somehow didn't hand back anything usable.
        if (node == nullptr) {
            return;
        }

        // Fold the newly-written bytes into both the node and the overall chain size, then drop
        // the reference acquire() handed out.
        node->expand_written(bytes_read);
        m_view.expand(bytes_read);
        node->release();

        // Chase whatever the last real read looked like: filled the slot completely? Double the
        // next prediction (clamped). Came up short? Shrink the prediction down toward it.
        if (bytes_read == m_current_size) {
            m_current_size = std::clamp(m_current_size * 2, m_min_size, m_max_size);
        } else {
            m_current_size = std::clamp(bytes_read, m_min_size, m_max_size);
        }
    }

    /**
     * @brief Drops the slot's reference when a read carried nothing.
     * @note No-ops on a null `node`.
     * @param node slot previously returned by `acquire()`.
     */
    void release(NodeReader* node) noexcept
    {
        if (node == nullptr) {
            return;
        }
        node->release();
    }

    /**
     * @brief Returns the predicted next chunk size.
     * @return size in bytes.
     */
    [[nodiscard]] std::size_t get_predicted_size() const noexcept
    {
        return m_current_size;
    }

    /**
     * @brief Returns the backing reader chain.
     * @return the reader.
     */
    [[nodiscard]] BufferReader& get_view() noexcept
    {
        return m_view;
    }

private:
    std::size_t m_min_size;
    std::size_t m_max_size;
    std::size_t m_current_size;
    BufferReader m_view;
};


} // namespace io::buffering
