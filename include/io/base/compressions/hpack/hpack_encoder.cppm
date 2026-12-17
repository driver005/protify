module;
#include <cassert>
#include <iterator>
#include <print>
#include <ranges>
export module io_base_compressions:hpack_encoder;

export import :hpack_types;
export import :hpack_table;

import interfaces;
import :shared;
import :shared_endian;
import interfaces;


import :hpack_flush_reason;
export namespace io::codec::hpack {

template<std::unsigned_integral UInt = std::uint32_t, int Width = 4>
    requires shared_codec::DecodeWidth<Width>
class HpackEncoder : public std::ranges::range_adaptor_closure<HpackEncoder<UInt, Width>>
{
public:
    using FlushCallback = std::function<void(std::span<const std::byte>, HpackFlushReason)>;

    /**
     * @brief Configures an encoder over a fixed header list; nothing is emitted yet.
     * @param table encoding-side table, mutated in place and kept in sync with the decoder.
     * @param headers header entries to encode, in order.
     * @param max_frame_size flush threshold for the internal buffer, in bytes.
     * @param on_flush callback receiving buffered bytes on overflow or at the end.
     * @param use_auto_policy true derives indexing policy per header name.
     * @param use_huffman true Huffman-codes string literals.
     */
    explicit HpackEncoder(
        HPackTable& table,
        std::span<const interfaces::io::HeaderEntry> headers,
        std::size_t max_frame_size,
        FlushCallback on_flush,
        bool use_auto_policy = true,
        bool use_huffman = true
    ) noexcept :
        m_table{table},
        m_headers{headers},
        m_flush_size{max_frame_size},
        m_on_flush{std::move(on_flush)},
        m_use_auto_policy{use_auto_policy},
        m_use_huffman{use_huffman}
    {
    }

    /** @brief Encodes every header, flushing on overflow and once at the end. */
    void operator()() const
    {
        // Fresh run, fresh buffer — reset the cursor before touching anything.
        m_buf_pos = 0;
        // Encode every header in order; emit() handles overflow flushes internally.
        for (const auto& entry: m_headers) {
            encode_entry(entry);
        }
        // Whatever's left in the buffer goes out as the final END flush.
        m_on_flush({m_buf.data(), m_buf_pos}, HpackFlushReason::END);
        m_buf_pos = 0;
    }

private:
    /**
     * @brief Appends one byte, flushing as soon as the buffer fills.
     * @param byte byte to append.
     */
    void emit(std::byte byte) const
    {
        // Append the byte, then check if that just filled the buffer to its threshold.
        m_buf[m_buf_pos++] = byte; // FIXME(clang-tidy): unchecked operator[], consider .at();
                                   // non-constant array index
        if (m_buf_pos == m_flush_size) {
            // Full up — flush what we've got and reset for the next batch.
            m_on_flush({m_buf.data(), m_buf_pos}, HpackFlushReason::OVERFLOW);
            m_buf_pos = 0;
        }
    }

    /**
     * @brief Feeds a byte range through `emit()`, one byte at a time.
     * @tparam R byte range type.
     * @param range bytes to drain.
     */
    template<typename R>
    void drain(R&& range) const
    {
        std::ranges::for_each(
            std::forward<R>(range),
            [this](std::byte byte)
            {
                emit(byte);
            }
        );
    }

    /**
     * @brief Views a string's characters as bytes, no copy.
     * @param view string to view.
     * @return lazy byte range over the same storage.
     */
    [[nodiscard]] auto string_view_to_byte(std::string_view view) const noexcept
    {
        return view | std::views::transform(
                          [](char character)
                          {
                              return static_cast<std::byte>(character);
                          }
                      );
    }

    /**
     * @brief Encodes a string as an HPACK string (RFC 7541 §5.2).
     * @param view literal to encode.
     * @return lazy range of length prefix and payload.
     */
    // FIXME(clang-tidy): bugprone-exception-escape — returns a lazy views::transform +
    // EncodeStringAdaptor pipeline; not confident every path through the adaptor's
    // construction/iteration machinery is provably noexcept without tracing std::ranges
    // internals, so not stripping the noexcept or adding a speculative try/catch here.
    [[nodiscard]] auto encode_string(std::string_view view) const noexcept
    {
        return this->string_view_to_byte(view) |
               shared_codec::lowlevel::EncodeStringAdaptor<Width>{m_use_huffman};
    }

    /**
     * @brief Emits an indexed field (RFC 7541 §6.1).
     * @param idx 1-based unified table index.
     */
    void encode_indexed(UInt idx) const
    {
        drain(
            idx | shared_codec::lowlevel::EncodeIntAdaptor<UInt>{
                      7U,
                      shared_codec::PrefixHelper::HPACK_INDEXED_FIELD
                  }
        );
    }

    /**
     * @brief Emits an incremental-indexing literal with an indexed name.
     * @param idx 1-based unified index of the name.
     * @param value literal value, also inserted into the table.
     */
    void encode_incremental(UInt idx, std::string_view value) const
    {
        // Emit the index integer (6-bit prefix) followed by the value's encoded string.
        drain(
            std::views::concat(
                idx |
                    shared_codec::lowlevel::EncodeIntAdaptor<UInt>{
                        6U,
                        shared_codec::PrefixHelper::HPACK_LITERAL_WITH_INDEXING
                    },
                encode_string(value)
            )
        );
        // Resolve the name behind `idx` and index the fresh pair into the dynamic table.
        std::visit(
            [&](const auto& ptr)
            {
                m_table.get().insert(ptr->get_name(), value);
            },
            m_table.get().at(idx)
        );
    }

    /**
     * @brief Emits an incremental-indexing literal with a new name.
     * @param name literal name, inserted into the table.
     * @param value literal value, inserted into the table.
     */
    void encode_incremental_new(std::string_view name, std::string_view value) const
    {
        // Prefix byte, then the name and value as encoded strings — no index needed since
        // both are fresh literals.
        drain(
            std::views::concat(
                std::views::single(
                    std::byte{
                        std::to_underlying(shared_codec::PrefixHelper::HPACK_LITERAL_WITH_INDEXING)
                    }
                ),
                encode_string(name),
                encode_string(value)
            )
        );
        // Cache the pair for future reuse.
        m_table.get().insert(name, value);
    }

    /**
     * @brief Emits an unindexed literal with an indexed name.
     * @param idx 1-based unified index of the name.
     * @param value literal value; the table stays untouched.
     */
    void encode_without_indexing(UInt idx, std::string_view value) const
    {
        drain(
            std::views::concat(
                idx |
                    shared_codec::lowlevel::EncodeIntAdaptor<UInt>{
                        4U,
                        shared_codec::PrefixHelper::HPACK_LITERAL_WITHOUT_INDEXING
                    },
                encode_string(value)
            )
        );
    }

    /**
     * @brief Emits an unindexed literal with a new name.
     * @param name literal name.
     * @param value literal value; the table stays untouched.
     */
    void encode_without_indexing_new(std::string_view name, std::string_view value) const
    {
        drain(
            std::views::concat(
                std::views::single(
                    std::byte{std::to_underlying(
                        shared_codec::PrefixHelper::HPACK_LITERAL_WITHOUT_INDEXING
                    )}
                ),
                encode_string(name),
                encode_string(value)
            )
        );
    }

    /**
     * @brief Emits a never-indexed literal with an indexed name.
     * @param idx 1-based unified index of the name.
     * @param value sensitive literal value; intermediaries must not index it.
     */
    void encode_never_indexed(UInt idx, std::string_view value) const
    {
        drain(
            std::views::concat(
                idx |
                    shared_codec::lowlevel::EncodeIntAdaptor<UInt>{
                        4U,
                        shared_codec::PrefixHelper::HPACK_LITERAL_NEVER_INDEXED
                    },
                encode_string(value)
            )
        );
    }

    /**
     * @brief Emits a never-indexed literal with a new name.
     * @param name sensitive literal name.
     * @param value sensitive literal value; never cached anywhere.
     */
    void encode_never_indexed_new(std::string_view name, std::string_view value) const
    {
        drain(
            std::views::concat(
                std::views::single(
                    std::byte{
                        std::to_underlying(shared_codec::PrefixHelper::HPACK_LITERAL_NEVER_INDEXED)
                    }
                ),
                encode_string(name),
                encode_string(value)
            )
        );
    }

    /**
     * @brief Splits a `cookie` header on `"; "` and encodes each crumb separately.
     * @param value raw, unsplit cookie value.
     */
    void encode_cookies(std::string_view value) const
    {
        static constexpr std::string_view SEP = "; ";
        // Split the raw cookie string on "; " and encode each crumb as its own field.
        std::ranges::for_each(
            std::views::split(value, SEP),
            [&](auto crumb_range)
            {
                std::string_view crumb{crumb_range.begin(), crumb_range.end()};
                // Skip empty crumbs (e.g. from a trailing separator) — nothing to encode.
                if (crumb.empty()) {
                    return;
                }
                // Always WithIndexing for crumbs — search first so a repeat crumb reuses its
                // existing table entry instead of getting re-literal'd.
                encode_hpack_field(
                    "cookie",
                    crumb,
                    EncodePolicy::WITH_INDEXING,
                    m_table.get().search("cookie", crumb)
                );
            }
        );
    }

    /**
     * @brief Dispatches one field to the cheapest representation available.
     * @param name header name to encode.
     * @param value header value to encode.
     * @param policy representation family to use.
     * @param result table search result for the pair.
     */
    void encode_hpack_field(
        std::string_view name,
        std::string_view value,
        EncodePolicy policy,
        shared_codec::SearchResult result
    ) const
    {
        switch (policy) {
            // Indexing allowed — pick the cheapest representation the search result affords.
            case EncodePolicy::WITH_INDEXING:
                if (result.is_full_match()) {
                    // Both name and value already in a table — just point at it.
                    encode_indexed(static_cast<UInt>(result.index()));
                } else if (result.found()) {
                    // Name's known, value's fresh — index the name, literal the value.
                    encode_incremental(static_cast<UInt>(result.index()), value);
                } else {
                    // Neither half is known — both go out as fresh literals.
                    encode_incremental_new(name, value);
                }
                break;
            // Caller doesn't want this cached, but the name can still ride an existing index.
            case EncodePolicy::WITHOUT_INDEXING:
                if (result.found()) {
                    encode_without_indexing(static_cast<UInt>(result.index()), value);
                } else {
                    encode_without_indexing_new(name, value);
                }
                break;
            // Sensitive header — same shape as WithoutIndexing, but flagged so intermediaries
            // must forward it unindexed too.
            case EncodePolicy::NEVER_INDEXED:
                if (result.found()) {
                    encode_never_indexed(static_cast<UInt>(result.index()), value);
                } else {
                    encode_never_indexed_new(name, value);
                }
                break;
        }
    }

    /**
     * @brief Encodes one entry, cookie splitting included.
     * @param entry entry to encode.
     */
    void encode_entry(const interfaces::io::HeaderEntry& entry) const
    {
        std::visit(
            [&](const auto& ptr)
            {
                using FieldType = std::decay_t<decltype(*ptr)>;
                // Static (Token-based) fields need their name translated to a string;
                // dynamic fields already store their name as one.
                std::string_view name;
                if constexpr (std::is_same_v<FieldType, interfaces::io::HeaderField<true>>) {
                    name = interfaces::io::types::TokenCodec::to_string(ptr->get_name());
                } else {
                    name = ptr->get_name();
                }

                const std::string_view VALUE = ptr->get_value();

                // Cookie gets a special encoding path (crumb-splitting) instead of the
                // normal single-field flow — bail out early once that's handled.
                if constexpr (std::is_same_v<FieldType, interfaces::io::HeaderField<true>>) {
                    if (ptr->get_name() == interfaces::io::types::Token::COOKIE) {
                        encode_cookies(VALUE);
                        return;
                    }
                }

                // Normal field — resolve the indexing policy and hand off to the decision
                // table that picks the actual wire representation.
                const EncodePolicy POLICY =
                    m_use_auto_policy ? HeaderPolicy::for_name(name) : EncodePolicy::WITH_INDEXING;
                encode_hpack_field(name, VALUE, POLICY, m_table.get().search(name, VALUE));
            },
            entry
        );
    }

    mutable std::reference_wrapper<HPackTable> m_table;
    std::span<const interfaces::io::HeaderEntry> m_headers;
    std::size_t m_flush_size;
    FlushCallback m_on_flush;
    bool m_use_auto_policy;
    bool m_use_huffman;
    mutable std::array<std::byte, 16'384> m_buf{};
    mutable std::size_t m_buf_pos{0};
};

} // namespace io::codec::hpack
