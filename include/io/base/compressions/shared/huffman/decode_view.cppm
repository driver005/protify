export module io_base_compressions:huffman_decode_view;
import std;
import error;
import :shared_types;


import :huffman_consts;
import :huffman_tables;
export namespace io::shared_codec::huffman {

// HuffmanDecodeView
//
// Lazy char-producing range over a std::byte input sequence.
//
// Algorithm: W-bit chunk FSM, buffer-drain pattern.
template<int W, std::ranges::input_range R>
    requires DecodeWidth<W> && std::same_as<std::ranges::range_value_t<R>, std::byte>
class HuffmanDecodeView
{
public:
    static constexpr int CHUNKS = 1 << W;
    static constexpr int CHUNKS_PER_BYTE = 8 / W;
    static constexpr int CHUNK_MASK = CHUNKS - 1;

    /**
     * @brief Returns the decode table, built on first use.
     * @note Building can throw, so it is deferred past static initialization.
     */
    [[nodiscard]] const TransTable<W>& get_table() const
    {
        static const TransTable<W> TABLE = build_table<W>();
        return TABLE;
    }

    class Iterator
    {
    public:
        using value_type = char;
        using difference_type = std::ptrdiff_t;
        using iterator_category = std::input_iterator_tag;
        using iterator_concept = std::input_iterator_tag;

        /** @brief Default ctor for sentinel/empty iterators only. */
        Iterator() = default;

        /**
         * @brief Attaches to `base` and decodes the first character.
         * @param base byte range to decode; only begin/end are held.
         */
        explicit Iterator(R& base, const TransTable<W>* table) :
            m_inner{std::ranges::begin(base)},
            m_end{std::ranges::end(base)},
            m_table{table}
        {
            advance();
        }

        /**
         * @brief Returns the current decoded character.
         * @return last symbol emitted.
         */
        [[nodiscard]] char operator*() const noexcept
        {
            return m_current;
        }

        /**
         * @brief Decodes the next character.
         * @return `*this`.
         */
        Iterator& operator++()
        {
            advance();
            return *this;
        }

        /** @brief Postfix step; the discarded copy is nobody's loss. */
        void operator++(int)
        {
            ++*this;
        }

        /**
         * @brief Sentinel check for range-for.
         * @return true once the FSM drains the input.
         */
        [[nodiscard]] bool operator==(std::default_sentinel_t /*unused*/) const noexcept
        {
            return m_done;
        }

    private:
        /**
         * @brief Decodes chunks until one whole symbol pops out.
         * @warning Malformed input throws `error::http::HuffmanDecodeError`.
         */
        void advance()
        {
            // Loop chunk-by-chunk until a real symbol pops out or the stream runs dry.
            while (true) {
                // Input's exhausted — only a clean finish if we're byte-aligned and any
                // leftover padding is a valid EOS prefix (7 bits or fewer); anything else is a
                // cut-off stream.
                if (m_inner == m_end) {
                    if (m_chunk_idx != 0) {
                        throw error::http::HuffmanDecodeError{"truncated Huffman stream"};
                    }
                    if (m_fsm != 0 && m_padding_bits > 7) {
                        throw error::http::HuffmanDecodeError{"truncated Huffman stream"};
                    }
                    m_done = true;
                    return;
                }

                // Pull the next W-bit chunk out of the current byte, advancing to the next byte
                // once every chunk in this one's been consumed.
                const int CHUNK = CHUNK_MASK & (std::to_integer<unsigned>(*m_inner) >>
                                                (8 - (W * (m_chunk_idx + 1))));

                if (++m_chunk_idx == CHUNKS_PER_BYTE) {
                    ++m_inner;
                    m_chunk_idx = 0;
                }

                // Table lookup drives the FSM to its next state and (maybe) hands back a
                // symbol.
                const auto& [ns, sym] = m_table->m_entries
                                            [(static_cast<std::size_t>(m_fsm) * CHUNKS) +
                                             CHUNK]; // FIXME(clang-tidy): unchecked operator[],
                                                     // consider .at(); non-constant array index
                m_fsm = ns;

                // A real symbol (< 256) is the common case — stash it and return. Otherwise
                // it's either a hard decode error (invalid code, stray EOS) or just more
                // padding bits accumulating with no symbol yet, so keep looping.
                if (sym < 256U) [[likely]] {
                    m_current = static_cast<char>(sym);
                    m_padding_bits = 0;
                    return;
                } else if (sym == 0xFF'FFU) [[unlikely]] {
                    throw error::http::HuffmanDecodeError{"invalid Huffman code"};
                } else if (sym == static_cast<std::uint16_t>(SYM_EOS)) {
                    throw error::http::HuffmanDecodeError{"EOS symbol in stream"};
                } else {
                    m_padding_bits += W;
                }
            }
        }

        std::ranges::iterator_t<R> m_inner;
        std::ranges::sentinel_t<R> m_end;
        const TransTable<W>* m_table{nullptr};
        std::uint32_t m_fsm{};
        int m_chunk_idx{};
        char m_current{};
        bool m_done{};
        int m_padding_bits{};
    };

    /** @brief Empty view with no backing range; defaulted only. */
    HuffmanDecodeView() = default;

    /**
     * @brief Wraps `base` for lazy Huffman decoding.
     * @param base byte range to decode.
     */
    explicit HuffmanDecodeView(R&& base) :
        m_base{std::move(base)}
    {
    }

    /** @brief Trivial destructor; `m_base` owns its storage. */
    ~HuffmanDecodeView() = default;

    /** @brief Deleted; copying the base range may be arbitrarily expensive. */
    HuffmanDecodeView(const HuffmanDecodeView&) = delete;
    /** @brief Deleted for the same reason as the copy ctor. */
    HuffmanDecodeView& operator=(const HuffmanDecodeView&) = delete;
    /** @brief Defaulted; moving relocates `m_base`. */
    HuffmanDecodeView(HuffmanDecodeView&&) = default;
    /** @brief Defaulted move-assign; same as the move ctor. */
    HuffmanDecodeView& operator=(HuffmanDecodeView&&) = default;

    /**
     * @brief Starts the lazy decode.
     * @return iterator primed on `m_base`.
     */
    [[nodiscard]] Iterator begin()
    {
        return Iterator{m_base, &get_table()};
    }

    /**
     * @brief Marks the end of decoding.
     * @return a default sentinel.
     */
    [[nodiscard]] std::default_sentinel_t end() const noexcept
    {
        return {};
    }

private:
    R m_base;
};

} // namespace io::shared_codec::huffman
