module;
#include <cassert>
#include <iterator>
#include <print>
#include <ranges>
export module io_base_compressions:hpack_decoder_adapter;

export import :hpack_types;
export import :hpack_table;

import interfaces;
import :shared;
import :shared_endian;
import interfaces;


export namespace io::codec::hpack {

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
        const auto REP_TYPE = shared_codec::PrefixDetector{}.hpack(REP);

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

} // namespace io::codec::hpack
