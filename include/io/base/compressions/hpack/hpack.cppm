module;
#include <cassert>
#include <iterator>
#include <print>
#include <ranges>
export module io_base_compressions:hpack;

export import :hpack_types;
export import :hpack_table;

import interfaces;
import :shared;
import :shared_endian;
import interfaces;

export namespace io::codec::hpack {

enum class HpackFlushReason : bool
{
    OVERFLOW,
    END
};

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
    [[nodiscard]] static auto string_view_to_byte(std::string_view view) noexcept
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
        return string_view_to_byte(view) |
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

template<std::unsigned_integral UInt = std::uint32_t>
class HpackTableSizeUpdateAdaptor :
    public std::ranges::range_adaptor_closure<HpackTableSizeUpdateAdaptor<UInt>>
{
public:
    /**
     * @brief Binds a table to resize when the adaptor runs.
     * @param table table to resize.
     */
    explicit HpackTableSizeUpdateAdaptor(HPackTable& table) noexcept :
        m_table{table}
    {
    }

    /**
     * @brief Resizes the table and emits the matching size update.
     * @param size new max size in bytes.
     * @return lazy range of encoded bytes.
     */
    [[nodiscard]] auto operator()(UInt size) const
    {
        // Apply the resize to the table first, then produce the matching wire bytes —
        // table and wire never get to disagree since this is the only path in.
        m_table.get().set_max_size(size);
        return size | shared_codec::lowlevel::EncodeIntAdaptor<UInt>{
                          5U,
                          shared_codec::PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE
                      };
    }

private:
    std::reference_wrapper<HPackTable> m_table;
};

template<
    std::unsigned_integral UInt = std::uint32_t,
    int Width = 4,
    typename Target = interfaces::io::IRequest>
    requires shared_codec::DecodeWidth<Width>
class HpackDecoderAdapter :
    public std::ranges::range_adaptor_closure<HpackDecoderAdapter<UInt, Width, Target>>
{
public:
    /**
     * @brief Binds a decoder to its table and header sink.
     * @param table decoding-side table, mutated in place.
     * @param target sink receiving decoded headers.
     */
    explicit HpackDecoderAdapter(HPackTable& table, Target& target) noexcept :
        m_table{table},
        m_target{target}
    {
    }

    /**
     * @brief Decodes a whole field block into the target.
     * @tparam R viewable range of `std::byte`.
     * @param range encoded bytes to decode.
     * @return total bytes consumed.
     * @throws error::http::DecodeError on an unknown representation byte.
     */
    template<std::ranges::viewable_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    [[nodiscard]] std::size_t operator()(R&& range) const
    {
        auto data = std::forward<R>(range);
        const auto TOTAL = static_cast<std::size_t>(std::ranges::distance(data));
        std::size_t offset = 0;


        // Walking `data` byte-by-byte is just how the loop advances — the actual
        // consumption is field-at-a-time via `offset`, so most iterations are no-ops
        // once `offset` has already caught up to (or past) the current position.
        std::ranges::for_each(
            data,
            [&](const std::byte&)
            {
                // Whole range's consumed, nothing left to decode.
                if (offset >= TOTAL) {
                    return;
                }

                // Slice from the current offset and classify the field sitting there.
                auto slice = data | std::views::drop(offset);
                const auto [rep_type, is_new] = detect(slice);

                // Dispatch to the matching decode_* helper and advance offset by however
                // many bytes it consumed.
                offset += [&]() -> std::size_t
                {
                    switch (rep_type) {
                        case shared_codec::PrefixHelper::HPACK_INDEXED_FIELD:
                            {
                                return decode_indexed(slice);
                            }

                        case shared_codec::PrefixHelper::HPACK_LITERAL_WITH_INDEXING:
                            {
                                return is_new ? decode_incremental_new(slice)
                                              : decode_incremental(slice);
                            }

                        case shared_codec::PrefixHelper::HPACK_LITERAL_NEVER_INDEXED:
                        case shared_codec::PrefixHelper::HPACK_LITERAL_WITHOUT_INDEXING:
                            {
                                return is_new ? decode_literal_new<false>(slice)
                                              : decode_literal<false>(slice, 4U);
                            }

                        case shared_codec::PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE:
                            {
                                return decode_table_size_update(slice);
                            }

                        default:
                            {
                                // High bits didn't match any known representation — peer sent
                                // garbage, nothing to do but bail.
                                throw error::http::DecodeError{"invalid HPACK representation type"};
                            }
                    }
                }();
            }
        );

        return offset;
    }

private:
    /**
     * @brief Classifies the next field's representation byte.
     * @tparam R viewable range of bytes.
     * @param range bytes starting at the field.
     * @return representation type and whether a new name follows.
     */
    template<std::ranges::viewable_range R>
    [[nodiscard]] std::pair<shared_codec::PrefixHelper, bool> detect(R&& range) const
    {
        // Peek the representation byte and classify its high bits.
        const auto REP = std::forward<R>(range) | std::views::take(1) |
                         io::shared_codec::endian::ReadBigEndianAdaptor<std::uint8_t>{};
        const auto REP_TYPE = shared_codec::PrefixDetector::hpack(REP);

        // Indexed Field and Dynamic Table Size Update have no "new name" variant, so
        // only check the zero-bits-below-prefix condition for the other types.
        const auto PREFIX_MASK = std::to_underlying(REP_TYPE);
        const bool IS_NEW =
            REP_TYPE != shared_codec::PrefixHelper::HPACK_INDEXED_FIELD &&
            REP_TYPE != shared_codec::PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE &&
            !(REP & ~PREFIX_MASK);

        return {REP_TYPE, IS_NEW};
    }

    /**
     * @brief Pushes a name-indexed literal, indexing it when asked.
     * @tparam Indexable true also inserts the pair into the dynamic table.
     * @param idx 1-based unified name index.
     * @param value decoded header value.
     * @throws error::http::InvalidIndexError<UInt> if `idx` is 0.
     */
    template<bool Indexable = true>
    void push_helper(UInt idx, std::string_view value) const
    {
        // 0 is never a valid index on the wire — a peer sending it is straight busted.
        if (idx == 0) {
            throw error::http::InvalidIndexError<UInt>{idx};
        }
        std::visit(
            [&](const auto& ptr)
            {
                if constexpr (Indexable) {
                    // Incremental indexing — insert into the dynamic table, then push
                    // the freshly-inserted entry (not the lookup we started from) so
                    // it reflects whatever ended up actually stored.
                    const auto INS_IDX = m_table.get().insert(ptr->get_name(), value);
                    if (
                        auto entry = m_table.get()[HPackStatic::STATIC_SIZE + 1 + INS_IDX]
                    ) { // FIXME(clang-tidy): unchecked operator[], consider .at()
                        add_field(*entry);
                    }
                } else {
                    // Without-indexing / never-indexed — push straight to the target,
                    // no table mutation.
                    m_target.get().add_header(ptr->get_name(), value);
                }
            },
            m_table.get().at(idx)
        );
    }

    /**
     * @brief Pushes a new-name literal, indexing the pair when asked.
     * @tparam Indexable true also inserts the pair into the dynamic table.
     * @param name decoded header name.
     * @param value decoded header value.
     * @throws error::http::EmptyNameError if `name` is empty.
     */
    template<bool Indexable = true>
    void push_helper_new(std::string_view name, std::string_view value) const
    {
        // RFC 7541 forbids an empty header name — no cap, straight reject it.
        if (name.empty()) {
            throw error::http::EmptyNameError{};
        }
        if constexpr (Indexable) {
            // Index the fresh pair, then push whatever actually landed in the table.
            const auto INS_IDX = m_table.get().insert(name, value);
            if (auto entry =
                    m_table
                        .get()[HPackStatic::STATIC_SIZE + 1 + INS_IDX]) { // FIXME(clang-tidy):
                                                                          // unchecked operator[],
                                                                          // consider .at()
                add_field(*entry);
            }
        } else {
            // No indexing — straight to the target.
            m_target.get().add_header(name, value);
        }
    }

    /**
     * @brief Adds a resolved entry to the target, tokens stringified.
     * @param entry entry to add.
     */
    void add_field(const interfaces::io::HeaderEntry& entry) const
    {
        std::visit(
            [&](const auto& ptr)
            {
                using FieldType = std::decay_t<decltype(*ptr)>;
                // Static fields store a Token, not a string — translate it back before
                // it reaches the sink, which only deals in strings.
                if constexpr (std::is_same_v<FieldType, interfaces::io::HeaderField<true>>) {
                    m_target.get().add_header(
                        interfaces::io::types::TokenCodec::to_string(ptr->get_name()),
                        ptr->get_value()
                    );
                } else {
                    m_target.get().add_header(ptr->get_name(), ptr->get_value());
                }
            },
            entry
        );
    }

    // 1xxxxxxx
    /**
     * @brief Decodes an indexed field (RFC 7541 §6.1).
     * @tparam R viewable range starting at the representation byte.
     * @param range bytes to decode.
     * @return bytes consumed by the index integer.
     * @throws error::http::InvalidIndexError<UInt> if the index is 0.
     */
    template<std::ranges::viewable_range R>
    [[nodiscard]] std::size_t decode_indexed(R&& range) const
    {
        // Pull the 7-bit-prefixed integer index off the wire.
        const auto IDX =
            std::forward<R>(range) | shared_codec::lowlevel::DecodeIntAdaptor<UInt>{7U};
        // 0 is never valid — reject before it hits the table lookup.
        if (IDX.value() == 0) {
            throw error::http::InvalidIndexError<UInt>{IDX.value()};
        }
        // Resolve and push straight through, no literal to decode for this form.
        add_field(m_table.get().at(IDX.value()));
        return IDX.consumed();
    }

    // 01xxxxxx + value
    /**
     * @brief Decodes an incremental-indexing literal with an indexed name.
     * @tparam R viewable range starting at the representation byte.
     * @param range bytes to decode.
     * @return bytes consumed, index integer plus value string.
     */
    template<std::ranges::viewable_range R>
    [[nodiscard]] std::size_t decode_incremental(R&& range) const
    {
        auto data = std::forward<R>(range);
        // Decode the name index (6-bit prefix) first — `data` is reused right after for the
        // value string, so this first pass reads it as an lvalue rather than forwarding
        // (potentially moving-from) it; the actual forward happens only at the last use below.
        const auto IDX = data | shared_codec::lowlevel::DecodeIntAdaptor<UInt>{6U};
        auto [value, value_size] = std::forward<R>(data) | std::views::drop(IDX.consumed()) |
                                   shared_codec::lowlevel::DecodeStringAdaptor<Width>{};
        // Indexable — the pair gets cached in the dynamic table on the way to the request.
        push_helper<true>(IDX.value(), value);
        return IDX.consumed() + value_size;
    }

    // 01000000 + name + value
    /**
     * @brief Decodes an incremental-indexing literal with a new name.
     * @tparam R viewable range starting at the representation byte.
     * @param range bytes to decode.
     * @return bytes consumed, name plus value strings.
     */
    template<std::ranges::viewable_range R>
    [[nodiscard]] std::size_t decode_incremental_new(R&& range) const
    {
        auto data = std::forward<R>(range);
        // Skip the single prefix byte and decode the literal name string.
        auto [name, name_size] =
            data | std::views::drop(1) | shared_codec::lowlevel::DecodeStringAdaptor<Width>{};
        // Fold the prefix byte into name_size so the running offset stays correct.
        ++name_size;

        // Value string picks up right where the name left off.
        auto [value, value_size] = data | std::views::drop(name_size) |
                                   shared_codec::lowlevel::DecodeStringAdaptor<Width>{};

        // Both are fresh — index the pair together.
        push_helper_new<true>(name, value);
        return name_size + value_size;
    }

    // 0000xxxx / 0001xxxx + value
    /**
     * @brief Decodes an unindexed or never-indexed literal with an indexed name.
     * @tparam Indexable forwarded to `push_helper`, always false here.
     * @tparam R viewable range starting at the representation byte.
     * @param range bytes to decode.
     * @param prefix_bits index prefix width, 4 bits for both variants.
     * @return bytes consumed, index integer plus value string.
     */
    template<bool Indexable, std::ranges::viewable_range R>
    [[nodiscard]] std::size_t decode_literal(R&& range, std::uint8_t prefix_bits) const
    {
        auto data = std::forward<R>(range);
        // Decode the name index, width given by the caller (4 bits for both variants
        // that reach this helper), then the literal value string right after it.
        const auto IDX = data | shared_codec::lowlevel::DecodeIntAdaptor<UInt>{prefix_bits};
        auto [value, value_size] = data | std::views::drop(IDX.consumed()) |
                                   shared_codec::lowlevel::DecodeStringAdaptor<Width>{};
        // Both callers pass Indexable = false — never cached, straight to the request.
        push_helper<Indexable>(IDX.value(), value);
        return IDX.consumed() + value_size;
    }

    // 00000000 / 00010000 + name + value
    /**
     * @brief Decodes an unindexed or never-indexed literal with a new name.
     * @tparam Indexable forwarded to `push_helper_new`, always false here.
     * @tparam R viewable range starting at the representation byte.
     * @param range bytes to decode.
     * @return bytes consumed, name plus value strings.
     */
    template<bool Indexable, std::ranges::viewable_range R>
    [[nodiscard]] std::size_t decode_literal_new(R&& range) const
    {
        auto data = std::forward<R>(range);
        // Same prefix-byte-skip-then-decode-name shape as decode_incremental_new().
        auto [name, name_size] =
            data | std::views::drop(1) | shared_codec::lowlevel::DecodeStringAdaptor<Width>{};
        ++name_size;

        auto [value, value_size] = data | std::views::drop(name_size) |
                                   shared_codec::lowlevel::DecodeStringAdaptor<Width>{};

        // Both callers pass Indexable = false — pushed unindexed to the request.
        push_helper_new<Indexable>(name, value);
        return name_size + value_size;
    }

    // 001xxxxx
    /**
     * @brief Applies a dynamic table size update (RFC 7541 §6.3).
     * @tparam R viewable range starting at the representation byte.
     * @param data bytes to decode.
     * @return bytes consumed by the size integer.
     * @throws error::http::TableSizeError if the size exceeds the negotiated max.
     */
    template<std::ranges::viewable_range R>
    [[nodiscard]] std::size_t decode_table_size_update(R&& data) const
    {
        // Decode the 5-bit-prefixed new size integer.
        const auto NEW_SIZE =
            std::forward<R>(data) | shared_codec::lowlevel::DecodeIntAdaptor<UInt>{5U};
        // Peer isn't allowed to grow past whatever was negotiated for this table.
        if (NEW_SIZE.value() > m_table.get().max_size()) {
            throw error::http::TableSizeError{NEW_SIZE.value(), m_table.get().max_size()};
        }
        // Within bounds — apply it, evicting oldest entries as needed under the hood.
        m_table.get().set_max_size(NEW_SIZE.value());
        return NEW_SIZE.consumed();
    }

    std::reference_wrapper<HPackTable> m_table;
    std::reference_wrapper<Target> m_target;
};

template<std::unsigned_integral UInt = std::uint32_t, int Width = 4>
    requires shared_codec::DecodeWidth<Width>
class Hpack
{
public:
    /**
     * @brief Builds the codec facade with separate send and receive tables.
     * @param decoding_table table used for inbound headers.
     * @param encoding_table table used for outbound headers.
     * @param req sink for inbound headers on a server.
     * @param res response whose headers get encoded, and client-side inbound sink.
     * @param is_server true decodes inbound headers into `req`.
     * @param use_huffman true Huffman-codes encoded string literals.
     */
    explicit Hpack(
        HPackTable& decoding_table,
        HPackTable& encoding_table,
        interfaces::io::IRequest& req,
        interfaces::io::IResponse& res,
        bool is_server,
        bool use_huffman = true
    ) noexcept :
        m_encoding_table{encoding_table},
        m_decoding_table{decoding_table},
        m_request{req},
        m_response{res},
        m_is_server{is_server},
        m_use_huffman{use_huffman}
    {
    }

    /**
     * @brief Builds an encoder over the response's current headers.
     * @tparam R unused, kept for symmetry with `decode()`.
     * @param on_flush callback receiving encoded bytes on flush.
     * @param use_auto_policy true derives indexing policy per header name.
     * @return a configured encoder, ready to invoke.
     */
    template<std::ranges::range R>
    [[nodiscard]] auto
    encode(HpackEncoder<UInt, Width>::FlushCallback&& on_flush, bool use_auto_policy = true)
    {
        return HpackEncoder<UInt, Width>{
            m_encoding_table,
            m_response.get().get_headers(),
            std::move(on_flush),
            use_auto_policy,
            m_use_huffman,
        };
    }

    /**
     * @brief Decodes a block into the role's sink: request on server, response on client.
     * @tparam R viewable range of `std::byte`.
     * @param data encoded bytes to decode.
     * @return total bytes consumed.
     * @throws error::http::DecodeError on an unknown representation byte.
     */
    template<std::ranges::viewable_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    [[nodiscard]] std::size_t decode(R&& data)
    {
        if (m_is_server) {
            return std::views::all(std::forward<R>(data)) |
                   HpackDecoderAdapter<UInt, Width, interfaces::io::IRequest>{
                       m_decoding_table,
                       m_request
                   };
        }
        return std::views::all(std::forward<R>(data)) |
               HpackDecoderAdapter<UInt, Width, interfaces::io::IResponse>{
                   m_decoding_table,
                   m_response
               };
    }

    /**
     * @brief Decodes a block into a caller-supplied request.
     * @tparam R viewable range of `std::byte`.
     * @param target request receiving the decoded fields.
     * @param data encoded bytes to decode.
     * @return total bytes consumed.
     * @throws error::http::DecodeError on an unknown representation byte.
     */
    template<std::ranges::viewable_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    [[nodiscard]] std::size_t decode_into(interfaces::io::IRequest& target, R&& data)
    {
        return std::views::all(std::forward<R>(data)) |
               HpackDecoderAdapter<UInt, Width>{m_decoding_table, target};
    }

    /**
     * @brief Resizes the encoding table and emits the size update bytes.
     * @param size new max size in bytes.
     * @return lazy range of encoded bytes.
     */
    [[nodiscard]] auto encode_table_size_update(UInt size)
    {
        return size | HpackTableSizeUpdateAdaptor<UInt>{m_encoding_table};
    }

private:
    std::reference_wrapper<HPackTable> m_encoding_table;
    std::reference_wrapper<HPackTable> m_decoding_table;
    std::reference_wrapper<interfaces::io::IRequest> m_request;
    std::reference_wrapper<interfaces::io::IResponse> m_response;
    bool m_is_server;
    bool m_use_huffman;
};

} // namespace io::codec::hpack

// export namespace io::codec::hpack {
// static constexpr std::string COOKIE_SEPARATOR = "; ";
//
// template <std::unsigned_integral UInt = std::uint32_t, int Width = 4>
//     requires shared_codec::DecodeWidth<Width>
// class Hpack {
//   public:
//     explicit Hpack(HPackTable &decoding_table, HPackTable &encoding_table,
//     shared::http::HttpRequest &req,
//                    shared::http::HttpResponse &res)
//         : m_decoding_table(decoding_table), m_encoding_table(encoding_table), m_huffman{},
//         m_request{req},
//           m_response{res} {}
//
//     template <std::output_iterator<std::uint8_t> Out>
//     void encode(Out out, bool use_auto_encoding_policy = true) {
//         for (const auto &field_variant : m_response.get().get_headers()) {
//             std::visit(
//                 [&](const auto &ptr) {
//                     if (!ptr)
//                         return;
//
//                     using FieldType = std::decay_t<decltype(*ptr)>;
//
//                     if constexpr (std::is_same_v<FieldType,
//                     io::interfaces::io::HeaderField<true>>)
//                     {
//                         if (ptr->get_name() == "cookie") {
//                             encode_cookies(ptr->get_value(), out);
//                             return;
//                         }
//                     }
//
//                     const auto name = ptr->get_name();
//                     const auto value = ptr->get_value();
//
//                     const EncodePolicy policy =
//                         use_auto_encoding_policy ? HeaderPolicy::for_name(name) :
//                         EncodePolicy::WITH_INDEXING;
//
//                     shared_codec::SearchResult result = m_encoding_table.get().search(name,
//                     value);
//
//                     switch (policy) {
//                     case EncodePolicy::WITH_INDEXING:
//                         if (result.is_full_match()) {
//                             encode_indexed(result.index(), out);
//                         } else if (result.found()) {
//                             encode_incremental(result.index(), value, out);
//                         } else {
//                             encode_incremental_new(name, value, out);
//                         }
//                         break;
//
//                     case EncodePolicy::WITHOUT_INDEXING:
//                         if (result.found()) {
//                             encode_without_indexing(result.index(), value, out);
//                         } else {
//                             encode_without_indexing_new(name, value, out);
//                         }
//                         break;
//
//                     case EncodePolicy::NEVER_INDEXED:
//                         if (result.found()) {
//                             encode_never_indexed(result.index(), value, out);
//                         } else {
//                             encode_never_indexed_new(name, value, out);
//                         }
//                         break;
//                     }
//                 },
//                 field_variant);
//         }
//     }
//
//     void decode(std::span<const std::uint8_t> data) {
//         std::size_t pos = 0;
//
//         while (pos < data.size()) {
//             auto [rep_type, new_variant] = get_representation_type(data, pos);
//             switch (rep_type) {
//             case shared_codec::PrefixHelper::HpackIndexedField:
//                 decode_indexed(data, pos);
//                 break;
//             case shared_codec::PrefixHelper::HpackLiteralWithIndexing: {
//                 new_variant ? decode_incremental_new(data, pos) : decode_incremental(data, pos);
//                 break;
//             }
//             case shared_codec::PrefixHelper::HpackLiteralWithoutIndexing:
//                 new_variant ? decode_without_indexing_new(data, pos) :
//                 decode_without_indexing(data, pos); break;
//             case shared_codec::PrefixHelper::HpackLiteralNeverIndexed:
//                 new_variant ? decode_never_indexed_new(data, pos) : decode_never_indexed(data,
//                 pos); break;
//             case shared_codec::PrefixHelper::HpackDynamicTableSizeUpdate:
//                 decode_table_size_update(data, pos);
//                 break;
//             default:
//                 throw error::http::DecodeError{"Invalid HPACK representation type"};
//             }
//         }
//     }
//
//     void add_field(const interfaces::io::HeaderEntry &entry) {
//         std::visit([&](const auto &f) { add_field(f); }, entry);
//     }
//
//     template <bool IsStatic>
//     void add_field(std::shared_ptr<interfaces::io::HeaderField<IsStatic>> field) {
//         m_request.get().insert(field);
//     }
//
//   private:
//     // Representation type detection
//     std::pair<shared_codec::PrefixHelper, bool> get_representation_type(std::span<const
//     std::uint8_t> data,
//                                                                         std::size_t &pos) {
//         std::uint8_t rep = data[pos];
//         auto rep_type = shared_codec::PrefixDetector::hpack(rep);
//         bool new_variant = false;
//
//         // IndexedField and DynamicTableSizeUpdate have no new-variant form.
//         if (rep_type != shared_codec::PrefixHelper::HpackIndexedField &&
//             rep_type != shared_codec::PrefixHelper::HpackDynamicTableSizeUpdate) {
//             // All non-prefix bits are 0 → new variant (literal name follows).
//             if (!(rep & ~std::to_underlying(rep_type))) {
//                 new_variant = true;
//             }
//         }
//
//         return {rep_type, new_variant};
//     }
//
//     // Cookies
//
//     template <std::output_iterator<std::uint8_t> Out>
//     void encode_cookies(std::string_view value, Out out) {
//         for (auto crumb_range : std::views::split(value, COOKIE_SEPARATOR)) {
//             std::string_view crumb{crumb_range.begin(), crumb_range.end()};
//             if (crumb.empty())
//                 continue;
//
//             shared_codec::SearchResult result = m_encoding_table.get().search("cookie", crumb);
//
//             if (result.is_full_match()) {
//                 encode_indexed(result.index(), out);
//             } else if (result.found()) {
//                 encode_incremental(result.index(), crumb, out);
//             } else {
//                 encode_incremental_new("cookie", crumb, out);
//             }
//         }
//     }
//
//     // Helper
//
//     template <bool IsIndexable = true, bool IsDecoder = true>
//     void push_helper(UInt idx, std::string_view value) {
//         std::println("Pushing field with index {} and value '{}'", idx, value);
//         if (idx == 0)
//             throw error::http::InvalidIndexError{idx};
//
//         auto field = m_decoding_table.get().at(idx);
//
//         std::visit(
//             [&](auto &&field_ptr) {
//                 if constexpr (IsIndexable) {
//                     std::visit(
//                         [&](auto &&inserted_field_ptr) {
//                             if (inserted_field_ptr) {
//                                 m_request.get().insert(inserted_field_ptr);
//                             }
//                         },
//                         [&] -> interfaces::io::HeaderEntry {
//                             if constexpr (IsDecoder) {
//                                 auto ins_idx =
//                                 m_decoding_table.get().insert(field_ptr->get_name(), value);
//                                 return m_decoding_table.get()[HPackStatic::STATIC_SIZE + 1 +
//                                 ins_idx].value();
//                             } else {
//                                 auto ins_idx =
//                                 m_encoding_table.get().insert(field_ptr->get_name(), value);
//                                 return m_encoding_table.get()[HPackStatic::STATIC_SIZE + 1 +
//                                 ins_idx].value();
//                             }
//                         }());
//
//                 } else {
//                     m_request.get().insert(field_ptr->get_name(), value);
//                 }
//             },
//             field);
//     }
//
//     template <bool IsIndexable = true, bool IsDecoder = true>
//     void push_helper_new_entry(std::string_view name, std::string_view value) {
//         if (name.empty())
//             throw error::http::EmptyNameError{};
//
//         if constexpr (IsIndexable) {
//             const auto new_field = [&] -> interfaces::io::HeaderEntry {
//                 if constexpr (IsDecoder) {
//                     auto ins_idx = m_decoding_table.get().insert(name, value);
//                     return m_decoding_table.get()[HPackStatic::STATIC_SIZE + 1 +
//                     ins_idx].value();
//                 } else {
//                     auto ins_idx = m_encoding_table.get().insert(name, value);
//                     return m_encoding_table.get()[HPackStatic::STATIC_SIZE + 1 +
//                     ins_idx].value();
//                 }
//             }();
//
//             std::visit(
//                 [&](auto &&inserted_field_ptr) {
//                     if (inserted_field_ptr) {
//                         m_request.get().insert(inserted_field_ptr);
//                     }
//                 },
//                 new_field);
//         } else {
//             m_request.get().insert(name, value);
//         }
//     }
//
//     // Encode primitives
//
//     // 1xxxxxxx
//     template <std::output_iterator<std::uint8_t> Out>
//     void encode_indexed(UInt idx, Out out) {
//         shared_codec::raw::Atom<UInt, Width>::encode_int(idx, 7u,
//         shared_codec::PrefixHelper::HpackIndexedField, out);
//     }
//
//     // 01xxxxxx + value string
//     template <std::output_iterator<std::uint8_t> Out>
//     void encode_incremental(UInt idx, std::string_view value, Out out) {
//         shared_codec::raw::Atom<UInt, Width>::encode_int(idx, 6u,
//         shared_codec::PrefixHelper::HpackLiteralWithIndexing,
//                                                          out);
//         shared_codec::raw::Atom<UInt, Width>::encode_stirng(&m_huffman, value, out);
//
//         push_helper<true, false>(idx, value);
//     }
//
//     // 01000000 + name string + value string
//     template <std::output_iterator<std::uint8_t> Out>
//     void encode_incremental_new(std::string_view name, std::string_view value, Out out) {
//         *out++ = std::to_underlying(shared_codec::PrefixHelper::HpackLiteralWithIndexing);
//         shared_codec::raw::Atom<UInt, Width>::encode_stirng(&m_huffman, name, out);
//         shared_codec::raw::Atom<UInt, Width>::encode_stirng(&m_huffman, value, out);
//
//         push_helper_new_entry<true, false>(name, value);
//     }
//
//     // 0000xxxx + value string
//     template <std::output_iterator<std::uint8_t> Out>
//     void encode_without_indexing(UInt idx, std::string_view value, Out out) {
//         shared_codec::raw::Atom<UInt, Width>::encode_int(idx, 4u,
//                                                          shared_codec::PrefixHelper::HpackLiteralWithoutIndexing,
//                                                          out);
//         shared_codec::raw::Atom<UInt, Width>::encode_stirng(&m_huffman, value, out);
//     }
//
//     // 00000000 + name string + value string
//     template <std::output_iterator<std::uint8_t> Out>
//     void encode_without_indexing_new(std::string_view name, std::string_view value, Out out) {
//         *out++ = std::to_underlying(shared_codec::PrefixHelper::HpackLiteralWithoutIndexing);
//         shared_codec::raw::Atom<UInt, Width>::encode_stirng(&m_huffman, name, out);
//         shared_codec::raw::Atom<UInt, Width>::encode_stirng(&m_huffman, value, out);
//     }
//
//     // 0001xxxx + value string
//     template <std::output_iterator<std::uint8_t> Out>
//     void encode_never_indexed(UInt idx, std::string_view value, Out out) {
//         shared_codec::raw::Atom<UInt, Width>::encode_int(idx, 4u,
//         shared_codec::PrefixHelper::HpackLiteralNeverIndexed,
//                                                          out);
//         shared_codec::raw::Atom<UInt, Width>::encode_stirng(&m_huffman, value, out);
//     }
//
//     // 00010000 + name string + value string
//     template <std::output_iterator<std::uint8_t> Out>
//     void encode_never_indexed_new(std::string_view name, std::string_view value, Out out) {
//         *out++ = std::to_underlying(shared_codec::PrefixHelper::HpackLiteralNeverIndexed);
//         shared_codec::raw::Atom<UInt, Width>::encode_stirng(&m_huffman, name, out);
//         shared_codec::raw::Atom<UInt, Width>::encode_stirng(&m_huffman, value, out);
//     }
//
//     // 001xxxxx
//     template <std::output_iterator<std::uint8_t> Out>
//     void encode_table_size_update(UInt size, Out out) {
//         m_encoding_table.get().set_max_size(size);
//
//         shared_codec::raw::Atom<UInt, Width>::encode_int(size, 5u,
//                                                          shared_codec::PrefixHelper::HpackDynamicTableSizeUpdate,
//                                                          out);
//     }
//
//     // Decode primitives
//
//     // 1xxxxxxx
//     void decode_indexed(std::span<const std::uint8_t> data, std::size_t &pos) {
//         const auto idx = shared_codec::raw::Atom<UInt, Width>::decode_int(data, pos, 7u);
//         if (idx.value() == 0)
//             throw error::http::InvalidIndexError<UInt>{idx.value()};
//
//         add_field(m_decoding_table.get().at(idx.value()));
//     }
//
//     // 01xxxxxx
//     void decode_incremental(std::span<const std::uint8_t> data, std::size_t &pos) {
//         const auto idx = shared_codec::raw::Atom<UInt, Width>::decode_int(data, pos, 6u);
//         const auto value = shared_codec::raw::Atom<UInt, Width>::decode_string(m_huffman, data,
//         pos);
//
//         push_helper<>(idx.value(), value);
//     }
//
//     // 01000000
//     void decode_incremental_new(std::span<const std::uint8_t> data, std::size_t &pos) {
//         const auto name = shared_codec::raw::Atom<UInt, Width>::decode_string(m_huffman, data,
//         pos); const auto value = shared_codec::raw::Atom<UInt, Width>::decode_string(m_huffman,
//         data, pos);
//
//         push_helper_new_entry<>(name, value);
//     }
//
//     // 0000xxxx
//     void decode_without_indexing(std::span<const std::uint8_t> data, std::size_t &pos) {
//         const auto idx = shared_codec::raw::Atom<UInt, Width>::decode_int(data, pos, 4u);
//         const auto value = shared_codec::raw::Atom<UInt, Width>::decode_string(m_huffman, data,
//         pos);
//
//         push_helper<false>(idx.value(), value);
//     }
//
//     // 00000000
//     void decode_without_indexing_new(std::span<const std::uint8_t> data, std::size_t &pos) {
//         auto name = shared_codec::raw::Atom<UInt, Width>::decode_string(m_huffman, data, pos);
//         const auto value = shared_codec::raw::Atom<UInt, Width>::decode_string(m_huffman, data,
//         pos);
//
//         push_helper_new_entry<false>(name, value);
//     }
//
//     // 0001xxxx
//     void decode_never_indexed(std::span<const std::uint8_t> data, std::size_t &pos) {
//         const auto idx = shared_codec::raw::Atom<UInt, Width>::decode_int(data, pos, 4u);
//         const auto value = shared_codec::raw::Atom<UInt, Width>::decode_string(m_huffman, data,
//         pos);
//
//         push_helper<false>(idx.value(), value);
//     }
//
//     // 00010000
//     void decode_never_indexed_new(std::span<const std::uint8_t> data, std::size_t &pos) {
//         auto name = shared_codec::raw::Atom<UInt, Width>::decode_string(m_huffman, data, pos);
//         const auto value = shared_codec::raw::Atom<UInt, Width>::decode_string(m_huffman, data,
//         pos);
//
//         push_helper_new_entry<false>(name, value);
//     }
//
//     // 001xxxxx
//     void decode_table_size_update(std::span<const std::uint8_t> data, std::size_t &pos) {
//         const auto new_size = shared_codec::raw::Atom<UInt, Width>::decode_int(data, pos, 5u);
//         if (new_size.value() > m_decoding_table.get().max_size())
//             throw error::http::TableSizeError{new_size.value(),
//             m_decoding_table.get().max_size()};
//
//         m_decoding_table.get().set_max_size(new_size.value());
//     }
//
//     std::reference_wrapper<HPackTable> m_decoding_table;
//     std::reference_wrapper<HPackTable> m_encoding_table;
//     shared_codec::huffman::Huffman<> m_huffman;
//     std::reference_wrapper<shared::http::HttpRequest> m_request;
//     std::reference_wrapper<shared::http::HttpResponse> m_response;
// };
//
// } // namespace io::codec::hpack
