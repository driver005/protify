export module io_base_compressions:qpack;

export import :qpack_types;
export import :qpack_table;

import :shared;
import error;

export namespace io::codec::qpack {

template<std::unsigned_integral UInt = std::uint32_t, int Width = 4>
    requires shared_codec::DecodeWidth<Width>
class QPack
{
public:
    static constexpr std::string COOKIE_SEPARATOR = "; ";

    /**
     * @brief Builds a codec with fresh send and receive tables.
     * @param table_size byte budget per table, 4096 by default.
     */
    explicit QPack(std::size_t table_size = 4'096) :
        m_decoding_table{std::make_shared<QPackTable>(table_size)},
        m_encoding_table{std::make_shared<QPackTable>(table_size)},
        m_huffman{},
        m_known_received_count{0},
        m_cookie_index{nullptr}
    {
    }

    /**
     * @brief Builds a codec over caller-supplied tables.
     * @param decoding_table inbound table, moved in.
     * @param encoding_table outbound table, moved in.
     */
    explicit QPack(
        std::shared_ptr<QPackTable> decoding_table,
        std::shared_ptr<QPackTable> encoding_table
    ) :
        m_decoding_table(std::move(decoding_table)),
        m_encoding_table(std::move(encoding_table)),
        m_huffman{},
        m_known_received_count{0},
        m_cookie_index{nullptr}
    {
    }

    // Encode a complete field section (request/response stream).
    /**
     * @brief Encodes pending headers as a complete field section (RFC 9204 §4.5).
     * @tparam Out output iterator over `std::uint8_t`.
     * @param out sink for the encoded bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode(Out out)
    {
        UInt required_insert_count = 0;

        // 1. First pass: Determine RIC based on the newest dynamic entry referenced
        for (const auto& field: m_table) {
            shared_codec::SearchResult result =
                m_encoding_table->search(field->get_name(), field->get_value());

            if (result.found() && !result.is_static()) {
                // RIC must be at least the absolute index of the largest used entry
                required_insert_count =
                    std::max(required_insert_count, static_cast<UInt>(result.index()));
            }
        }

        // Base gets fixed to the RIC from the first pass — every relative/post-base
        // index below is computed against this exact value.
        UInt base = required_insert_count;

        encode_field_section_prefix(required_insert_count, out);

        // 4. Second pass: Encode the actual instructions using the Base
        for (const auto& field: m_table) {
            shared_codec::SearchResult result =
                m_encoding_table->search(field->get_name(), field->get_value());

            // Same three-way decision as HPACK: full match goes indexed, name-only match
            // goes literal-with-indexed-name, no match goes full fresh literal.
            if (result.is_full_match()) {
                encode_indexed_field(
                    static_cast<UInt>(result.index()),
                    result.is_static(),
                    base,
                    out
                );
            } else if (result.found()) {
                encode_indexed_name(
                    static_cast<UInt>(result.index()),
                    field->get_value(),
                    result.is_static(),
                    false,
                    base,
                    out
                );
            } else {
                encode_new_field(field->get_name(), field->get_value(), false, out);
            }
        }
    }

    // Decode a complete field section (request/response stream).
    /**
     * @brief Decodes a complete field section.
     * @param data encoded field section bytes.
     * @throws error::http::CompressionError on a blocked stream or unknown type.
     */
    void decode(std::span<const std::uint8_t> data)
    {
        std::size_t pos = 0;
        // Prefix first — need RIC and Base before any field line can be interpreted.
        auto [ric, base] = decode_field_section_prefix(data, pos);

        // Blocking check — can't safely resolve dynamic-table references the encoder
        // assumed if this side hasn't caught up to that many inserts yet.
        if (ric > m_decoding_table->insert_count()) {
            throw error::http::CompressionError{
                "Stream blocked: Required Insert Count not yet reached"
            };
        }

        // Walk field lines one at a time, dispatching on each line's representation type.
        while (pos < data.size()) {
            auto rep_type = shared_codec::PrefixDetector{}.qpack_stream(
                data[pos]
            ); // FIXME(clang-tidy): unchecked operator[], consider .at()

            switch (rep_type) {
                case shared_codec::PrefixHelper::HPACK_INDEXED_FIELD:
                    decode_indexed_field(data, pos, base);
                    break;
                case shared_codec::PrefixHelper::QPACK_INDEXED_NAME:
                    decode_indexed_name(data, pos, base);
                    break;
                case shared_codec::PrefixHelper::QPACK_NEW_FIELD:
                    decode_new_field(data, pos);
                    break;
                case shared_codec::PrefixHelper::QPACK_POST_BASE_INDEXED_FIELD:
                    decode_post_base_indexed_field(data, pos, base);
                    break;
                case shared_codec::PrefixHelper::QPACK_POST_BASE_INDEXED_NAME:
                    decode_post_base_indexed_name(data, pos, base);
                    break;
                default:
                    // Line's high bits didn't match any known field line type.
                    throw error::http::CompressionError{"Unknown QPACK field line representation"};
            }
        }
    }

    // Encode an encoder stream instruction sequence.
    /**
     * @brief Emits encoder stream instructions for the pending fields.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param out sink for the instruction bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_encoder_stream(Out out)
    {
        // Every field gets its own instruction, picked by how much of it's already
        // sitting in the table — full match just duplicates the existing entry, a
        // name-only match reuses the name and literals the value, and a total miss
        // ships both as fresh literals.
        for (const auto& field: m_table) {
            shared_codec::SearchResult result =
                m_encoding_table->search(field->get_name(), field->get_value());

            if (result.is_full_match()) {
                encode_duplicate(static_cast<UInt>(result.index()), result.is_static(), 0, out);
            } else if (result.found()) {
                encode_insert_with_indexed_name(
                    static_cast<UInt>(result.index()),
                    result.is_static(),
                    field->get_value(),
                    out
                );
            } else {
                encode_insert_with_literal_name(field->get_name(), field->get_value(), out);
            }
        }
    }

    // Decode an encoder stream instruction sequence.
    /**
     * @brief Applies encoder stream instructions to the decoding table.
     * @param data encoded instruction bytes.
     * @throws error::http::CompressionError on an unknown instruction type.
     */
    void decode_encoder_stream(std::span<const std::uint8_t> data)
    {
        std::size_t pos = 0;

        // Instructions keep coming until the buffer's drained, each one mutating the
        // decoding table so it tracks whatever the encoder's been indexing.
        while (pos < data.size()) {
            auto rep_type = shared_codec::PrefixDetector{}.qpack_encoder(
                data[pos]
            ); // FIXME(clang-tidy): unchecked operator[], consider .at()

            switch (rep_type) {
                case shared_codec::PrefixHelper::QPACK_INSERT_INDEXED_NAME:
                    decode_inserted_with_indexed_name(data, pos);
                    break;
                case shared_codec::PrefixHelper::QPACK_INSERT_LITERAL_NAME:
                    decode_inserted_with_literal_name(data, pos);
                    break;
                case shared_codec::PrefixHelper::QPACK_DYNAMIC_TABLE_SIZE_UPDATE:
                    {
                        // Capacity change — resize right away so later instructions in this
                        // same batch see the updated budget.
                        UInt new_size = decode_table_size_update(data, pos);
                        m_decoding_table->set_max_size(new_size);
                        break;
                    }
                case shared_codec::PrefixHelper::QPACK_DUPLICATE:
                    decode_duplicate(data, pos);
                    break;
                default:
                    throw error::http::CompressionError{"Unknown QPACK encoder stream instruction"};
            }
        }
    }

    // Decode a decoder stream instruction sequence.
    /**
     * @brief Applies decoder stream instructions; only increments work so far.
     * @param data encoded instruction bytes.
     * @throws error::http::CompressionError on an unknown instruction type.
     */
    void decode_decoder_stream(std::span<const std::uint8_t> data)
    {
        std::size_t pos = 0;

        // Same drain-until-empty shape as the encoder stream, but for instructions
        // flowing back from the peer about what it's received/processed.
        while (pos < data.size()) {
            auto rep_type = shared_codec::PrefixDetector{}.qpack_decoder(
                data[pos]
            ); // FIXME(clang-tidy): unchecked operator[], consider .at()

            switch (rep_type) {
                case shared_codec::PrefixHelper::QPACK_DEC_ACK:
                    {
                        UInt stream_id = decode_section_acknowledgment(data, pos);
                        (void)stream_id; // TODO: track known received count per stream
                        break;
                    }
                case shared_codec::PrefixHelper::QPACK_DEC_STREAM_CANCELLATION:
                    {
                        UInt stream_id = decode_stream_cancellation(data, pos);
                        (void)stream_id; // TODO: free blocked stream state
                        break;
                    }
                case shared_codec::PrefixHelper::QPACK_DEC_INSERT_COUNT_INCREMENT:
                    m_known_received_count += decode_insert_count_increment(data, pos);
                    break;
                default:
                    throw error::http::CompressionError{"Unknown QPACK decoder stream instruction"};
            }
        }
    }

    /**
     * @brief Emits a Section Acknowledgment instruction.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param stream_id stream whose field section is acknowledged.
     * @param out sink for the instruction bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_section_ack(UInt stream_id, Out out)
    {
        encode_section_acknowledgment(stream_id, out);
    }

    /**
     * @brief Emits a Stream Cancellation instruction.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param stream_id stream being cancelled.
     * @param out sink for the instruction bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_stream_cancel(UInt stream_id, Out out)
    {
        encode_stream_cancellation(stream_id, out);
    }

    /**
     * @brief Emits an Insert Count Increment instruction.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param increment amount to add to the peer's known-received count.
     * @param out sink for the instruction bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_insert_count_inc(UInt increment, Out out)
    {
        encode_insert_count_increment(increment, out);
    }

    /**
     * @brief Appends a field to the pending list.
     * @param field field to append.
     */
    void add_field(const std::shared_ptr<interfaces::io::HeaderField<>>& field)
    {
        m_table.push_back(field);
    }

    /**
     * @brief Replaces the pending field list.
     * @param table fields copied in.
     */
    void set_table(const std::vector<std::shared_ptr<interfaces::io::HeaderField<>>>& table)
    {
        m_table = table;
    }

private:
    // Helper

    // The ToBeIndexed template parameter indicates whether the field being pushed should be
    // added to the decoding table (true for encoder stream instructions, false for
    // request/response stream).
    /**
     * @brief Pushes a name-indexed literal, indexing it when asked.
     * @tparam IsDecoder true reads the decoding table, false the encoding one.
     * @tparam IsIndexable true inserts the pair instead of appending it.
     * @tparam IsIndexPostBase selects post-base or relative indexing.
     * @param idx index to resolve; 0 is never valid.
     * @param value decoded header value.
     * @param is_static whether `idx` addresses the static table.
     * @param base field section Base value, used for dynamic lookups.
     * @throws error::http::InvalidIndexError if `idx` is 0.
     * @warning `m_cookie_index` is dereferenced before the null check; first cookie may crash.
     */
    template<bool IsDecoder = true, bool IsIndexable = false, bool IsIndexPostBase = false>
    void push_helper(UInt idx, std::string_view value, bool is_static, std::size_t base)
    {
        // 0 is never a valid wire index — bail before touching either table.
        if (idx == 0) {
            throw error::http::InvalidIndexError{idx};
        }

        // Resolve the name behind `idx`, on whichever side (decoder/encoder) this
        // instantiation is wired for.
        auto field = [&]
        {
            if constexpr (IsDecoder) {
                return m_decoding_table->at<IsIndexPostBase>(idx, is_static, base);
            } else {
                return m_encoding_table->at<IsIndexPostBase>(idx, is_static, base);
            }
        }();

        std::visit(
            [&](auto&& field_ptr)
            {
                if constexpr (IsIndexable) {
                    // Encoder-stream-instruction path — cache the resolved pair into
                    // the dynamic table instead of appending it to `m_table`.
                    if constexpr (IsDecoder) {
                        m_decoding_table->insert(
                            std::string{field_ptr->get_name()},
                            std::string{value}
                        );
                    } else {
                        m_encoding_table->insert(
                            std::string{field_ptr->get_name()},
                            std::string{value}
                        );
                    }
                } else {
                    // Request/response stream path — a repeated `cookie` field folds
                    // into the existing entry (joined by "; ") instead of pushing a
                    // duplicate, mirroring HPACK's crumb-splitting in reverse.
                    const auto NAME = field_ptr->get_name();
                    if (NAME == "cookie") {
                        if (!m_cookie_index->is_empty()) {
                            m_cookie_index->set_value(
                                m_cookie_index->get_value() + COOKIE_SEPARATOR + std::string{value}
                            );
                        } else {
                            auto cookie_field = std::make_shared<interfaces::io::HeaderField<>>(
                                NAME,
                                std::string{value}
                            );
                            m_table.push_back(cookie_field);
                            m_cookie_index = cookie_field;
                        }
                    } else {
                        m_table.push_back(
                            std::make_shared<interfaces::io::HeaderField<>>(
                                NAME,
                                std::string{value}
                            )
                        );
                    }
                }
            },
            field
        );
    }

    /**
     * @brief Pushes a new-name literal, indexing it when asked.
     * @tparam IsDecoder true reads the decoding table, false the encoding one.
     * @tparam IsIndexable true inserts the pair instead of appending it.
     * @param name decoded header name.
     * @param value decoded header value.
     * @throws error::http::EmptyNameError if `name` is empty.
     * @warning Same null `m_cookie_index` deref as `push_helper()` on the first cookie.
     */
    template<bool IsDecoder = true, bool IsIndexable = false>
    void push_helper_new_entry(std::string_view name, std::string_view value)
    {
        // RFC 9204 forbids an empty header name, same as HPACK.
        if (name.empty()) {
            throw error::http::EmptyNameError{};
        }

        if constexpr (IsIndexable) {
            // Encoder-stream-instruction path — cache the fresh pair.
            if constexpr (IsDecoder) {
                m_decoding_table->insert(name, value);
            } else {
                m_encoding_table->insert(name, value);
            }
        } else {
            // Request/response stream path — same cookie-folding special case as
            // push_helper() above.
            if (name == "cookie") {
                if (!m_cookie_index->is_empty()) {
                    m_cookie_index->set_value(
                        m_cookie_index->get_value() + COOKIE_SEPARATOR + std::string{value}
                    );
                } else {
                    auto field = std::make_shared<interfaces::io::HeaderField<>>(
                        std::string{name},
                        std::string{value}
                    );
                    m_table.push_back(field);
                    m_cookie_index = field;
                }
            } else {
                m_table.push_back(
                    std::make_shared<interfaces::io::HeaderField<>>(
                        std::string{name},
                        std::string{value}
                    )
                );
            }
        }
    }

    /* Field section prefix */

    /**
     * @brief Emits the two-integer field section prefix (RFC 9204 §4.5.1).
     * @tparam Out output iterator over `std::uint8_t`.
     * @param ric unencoded Required Insert Count.
     * @param base Base value every field index is computed against.
     * @param out sink for the prefix bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_field_section_prefix(UInt ric, UInt base, Out out)
    {
        // Wrap RIC into its wire-compressed form first, then emit it.
        UInt enc_ric = m_encoding_table->encode_ric(ric);
        shared_codec::raw::Atom<UInt, Width>{}.encode_int(enc_ric, 8U, 0x00, out);

        // RFC 9204: Base = RIC + DeltaBase (Sign 0) OR Base = RIC - DeltaBase - 1 (Sign 1)
        if (base >= ric) {
            // Sign bit 0 (Positive or Zero Delta)
            shared_codec::raw::Atom<UInt, Width>{}.encode_int(base - ric, 7U, 0x00, out);
        } else {
            // Sign bit 1 (Negative Delta)
            shared_codec::raw::Atom<UInt, Width>{}.encode_int(ric - base - 1, 7U, 0x80, out);
        }
    }

    /**
     * @brief Decodes the field section prefix.
     * @param data field section bytes, positioned at the prefix.
     * @param pos cursor advanced past the prefix.
     * @return the decoded {Required Insert Count, Base} pair.
     * @throws error::http::TruncatedDataError if `data` ends inside the prefix.
     * @throws error::http::CompressionError if the negative delta base underflows.
     */
    std::pair<UInt, UInt>
    decode_field_section_prefix(std::span<const std::uint8_t> data, std::size_t& pos)
    {
        // Read the wire-encoded RIC and reverse the compression back to the true count.
        UInt enc_ric = shared_codec::raw::Atom<UInt, Width>{}.decode_int(data, pos, 8U).value();

        UInt req_insert_count = m_decoding_table->decode_ric(enc_ric);

        // Need at least one more byte for the sign bit / delta base.
        if (pos >= data.size()) {
            throw error::http::TruncatedDataError{};
        }

        // Sign bit lives in the delta base byte's top bit; read it before consuming
        // the integer itself.
        bool sign_bit =
            (data[pos] & 0x80) != 0; // FIXME(clang-tidy): unchecked operator[], consider .at()
        UInt delta_base = shared_codec::raw::Atom<UInt, Width>{}.decode_int(data, pos, 7U).value();

        UInt base = 0;
        if (!sign_bit) {
            base = req_insert_count + delta_base;
        } else {
            // Negative delta logic: Base = RIC - Delta - 1
            if (req_insert_count == 0 || delta_base >= req_insert_count) {
                throw error::http::CompressionError{"Negative Base calculation underflow"};
            }
            base = req_insert_count - delta_base - 1;
        }

        return {req_insert_count, base};
    }

    /* Encoder / Decoder stream operations */

    // Encode

    // The pattern is 1Txxxxxx
    /**
     * @brief Emits an Insert with Name Reference instruction.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param idx index of the name, in the table `is_static` selects.
     * @param is_static true sets the T-bit and addresses the static table.
     * @param value literal value, also inserted into the encoding table.
     * @param out sink for the instruction bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_insert_with_indexed_name(UInt idx, bool is_static, std::string_view value, Out out)
    {
        // Prefix is 1 (0x80), and T is the 7th bit (0x40)
        auto prefix = shared_codec::PrefixHelper::QPACK_INSERT_INDEXED_NAME;
        // Set the T-bit if it's a static entry.
        if (is_static) {
            prefix |= 0x40;
        }

        // We use a 5-bit prefix length because bits 3-7 are used for the integer value.
        shared_codec::raw::Atom<UInt, Width>{}.encode_int(idx, 6U, prefix, out);
        // Value gets emitted as a literal string right after the index.
        shared_codec::raw::Atom<UInt, Width>{}.encode_string(m_huffman, value, out);


        // Insert the resolved pair into the encoding table so later field sections
        // can reference it by index instead of re-sending it.
        push_helper<false, true>(idx, value, is_static, 0);
    }

    // The pattern is 01Hxxxxx
    /**
     * @brief Emits an Insert with Literal Name instruction.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param name literal name to insert.
     * @param value literal value to insert.
     * @param out sink for the instruction bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_insert_with_literal_name(std::string_view name, std::string_view value, Out out)
    {
        // Both name and value go out as literal strings — no table entry to reuse.
        shared_codec::raw::Atom<UInt, Width>{}.encode_string(m_huffman, name, out, 6U);
        shared_codec::raw::Atom<UInt, Width>{}.encode_string(m_huffman, value, out);

        // Index the fresh pair for future reuse.
        push_helper_new_entry<false, true>(std::string{name}, std::string{value});
    }

    // The pattern is 000xxxxx
    /**
     * @brief Emits a Duplicate instruction.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param idx dynamic index of the entry to duplicate.
     * @param out sink for the instruction bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_duplicate(UInt idx, Out out)
    {
        // We use a 5-bit prefix length because bits 3-7 are used for the integer value.
        shared_codec::raw::Atom<UInt, Width>{}.encode_int(
            idx,
            5U,
            shared_codec::PrefixHelper::QPACK_DUPLICATE,
            out
        );

        // Re-insert the referenced entry at the front — refreshes its age against
        // eviction without re-sending the literal name/value.
        m_encoding_table->insert(m_encoding_table->at(idx, false));
    }

    // The pattern is 001xxxxx
    /**
     * @brief Emits a Set Dynamic Table Capacity instruction and resizes.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param size new max size in bytes.
     * @param out sink for the instruction bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_table_size_update(UInt size, Out out)
    {
        // Resize first so table and wire state never get to disagree, same pattern as
        // HPACK's size-update adaptor.
        m_encoding_table->set_max_size(size);

        shared_codec::raw::Atom<UInt, Width>{}.encode_int(
            size,
            5U,
            shared_codec::PrefixHelper::QPACK_DYNAMIC_TABLE_SIZE_UPDATE,
            out
        );
    }

    // Decode

    // The pattern is 1Txxxxxx
    /**
     * @brief Decodes an Insert with Name Reference instruction.
     * @param data instruction bytes.
     * @param pos cursor advanced past the instruction.
     */
    void decode_inserted_with_indexed_name(std::span<const std::uint8_t> data, std::size_t& pos)
    {
        // Table-indexed name (T-bit carried on IDX), literal value right after it.
        const auto IDX =
            shared_codec::raw::Atom<UInt, Width>{}.template decode_int<1>(data, pos, 7U);
        const auto VALUE =
            shared_codec::raw::Atom<UInt, Width>{}.decode_string(m_huffman, data, pos);

        // Indexable — the resolved pair gets cached into the decoding table.
        push_helper<true, true>(IDX.value(), VALUE, IDX.is_static(), 0);
    }

    // The pattern is 01Hxxxxx
    /**
     * @brief Decodes an Insert with Literal Name instruction.
     * @param data instruction bytes.
     * @param pos cursor advanced past the instruction.
     */
    void decode_inserted_with_literal_name(std::span<const std::uint8_t> data, std::size_t& pos)
    {
        // Both name and value arrive as literals.
        const auto NAME =
            shared_codec::raw::Atom<UInt, Width>{}.decode_string(m_huffman, data, pos, 5U);
        const auto VALUE =
            shared_codec::raw::Atom<UInt, Width>{}.decode_string(m_huffman, data, pos);

        // Index the fresh pair into the decoding table.
        push_helper_new_entry<true, true>(NAME, VALUE);
    }

    // The pattern is 000xxxxx
    /**
     * @brief Decodes a Duplicate instruction and refreshes the entry.
     * @param data instruction bytes.
     * @param pos cursor advanced past the instruction.
     * @throws error::http::InvalidIndexError if the decoded index is 0.
     */
    void decode_duplicate(std::span<const std::uint8_t> data, std::size_t& pos)
    {
        // Decode the referenced index, reject the never-valid 0.
        const auto IDX = shared_codec::raw::Atom<UInt, Width>{}.decode_int(data, pos, 5U);
        if (IDX.value() == 0) {
            throw error::http::InvalidIndexError{IDX.value()};
        }

        // Re-insert the referenced entry at the front, same age-refresh as the encode side.
        m_decoding_table->insert(m_decoding_table->at<>(IDX, false));
    }

    // The pattern is 001xxxxx
    /**
     * @brief Decodes a Set Dynamic Table Capacity instruction.
     * @param data instruction bytes.
     * @param pos cursor advanced past the instruction.
     * @note The negotiated-maximum cap is a TODO; any peer size is applied.
     */
    void decode_table_size_update(std::span<const std::uint8_t> data, std::size_t& pos)
    {
        // Pull the new capacity off the wire.
        const auto NEW_SIZE = shared_codec::raw::Atom<UInt, Width>{}.decode_int(data, pos, 5U);
        // TODO: check the specs
        // if (new_size > m_decoding_table->max_size())
        //     throw error::http::TableSizeError{new_size, m_decoding_table->max_size()};

        m_decoding_table->set_max_size(NEW_SIZE);
    }

    /* Decoder Helper */

    // The pattern is  1xxxxxxx
    /**
     * @brief Emits a Section Acknowledgment instruction.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param size stream ID being acknowledged.
     * @param out sink for the instruction bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_section_acknowledgment(UInt size, Out out)
    {
        // We use a 7-bit prefix length because the first bit is used for the prefix.
        shared_codec::raw::Atom<UInt, Width>{}.encode_int(
            size,
            7U,
            shared_codec::PrefixHelper::QPACK_DEC_ACK,
            out
        );
    }

    // The pattern is  01xxxxxx
    /**
     * @brief Emits a Stream Cancellation instruction.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param size stream ID being cancelled.
     * @param out sink for the instruction bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_stream_cancellation(UInt size, Out out)
    {
        // We use a 6-bit prefix length because the first bit is used for the prefix.
        shared_codec::raw::Atom<UInt, Width>{}.encode_int(
            size,
            6U,
            shared_codec::PrefixHelper::QPACK_DEC_STREAM_CANCELLATION,
            out
        );
    }

    // The pattern is  00xxxxxx
    /**
     * @brief Emits an Insert Count Increment instruction.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param size increment amount.
     * @param out sink for the instruction bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_insert_count_increment(UInt size, Out out)
    {
        // We use a 6-bit prefix length because the first bit is used for the prefix.
        shared_codec::raw::Atom<UInt, Width>{}.encode_int(
            size,
            6U,
            shared_codec::PrefixHelper::QPACK_DEC_INSERT_COUNT_INCREMENT,
            out
        );
    }

    // The pattern is 1xxxxxxx
    /**
     * @brief Consumes a Section Acknowledgment instruction; bookkeeping is a TODO.
     * @param data instruction bytes.
     * @param pos cursor advanced past the instruction.
     * @warning Returns `void` but the caller expects a `UInt` stream ID.
     */
    void decode_section_acknowledgment(std::span<const std::uint8_t> data, std::size_t& pos)
    {
        // Consume the stream ID off the wire — actually acting on it is still a TODO
        // below, so for now this just logs it.
        const auto STREAM_ID =
            shared_codec::raw::Atom<UInt, Width>{}.decode_int(data, pos, 7U).value();
        std::print("Decoded Section Acknowledgment for stream ID: {}\n", STREAM_ID);

        // if (!m_blocked_streams.contains(stream_id))
        //     throw error::http::QpackDecoderStreamError{
        //         std::format("Section acknowledgment for unknown or unblocked stream {}",
        //         stream_id)};
        //
        // UInt ric = m_blocked_streams.at(stream_id);
        //
        // if (m_known_received_count < ric)
        //     throw error::http::QpackDecoderStreamError{std::format("Section acknowledgment
        //     for stream {} premature: "
        //                                                            "known_received_count={} <
        //                                                            required_insert_count={}",
        //                                                            stream_id,
        //                                                            m_known_received_count,
        //                                                            ric)};
        //
        // m_blocked_streams.erase(stream_id);
    }

    // The pattern is  01xxxxxx
    /**
     * @brief Consumes a Stream Cancellation instruction; state release is a TODO.
     * @param data instruction bytes.
     * @param pos cursor advanced past the instruction.
     * @warning Returns `void` but the caller expects a `UInt` stream ID.
     */
    void decode_stream_cancellation(std::span<const std::uint8_t> data, std::size_t& pos)
    {
        // Same "consume and log" stub shape as decode_section_acknowledgment() — freeing
        // blocked stream state is still a TODO.
        const auto STREAM_ID =
            shared_codec::raw::Atom<UInt, Width>{}.decode_int(data, pos, 6U).value();
        std::print("Decoded Section Acknowledgment for stream ID: {}\n", STREAM_ID);

        // TODO: implement logic to free blocked stream state associated with this stream ID
        // m_blocked_streams.erase(stream_id);
    }

    // The pattern is  00xxxxxx
    /**
     * @brief Applies an Insert Count Increment instruction.
     * @param data instruction bytes.
     * @param pos cursor advanced past the instruction.
     * @throws error::http::InvalidIndexError if the increment is 0.
     * @throws error::http::CompressionError if it exceeds the actual insert count.
     * @warning Already mutates the count, yet the caller adds its `void` return.
     */
    void decode_insert_count_increment(std::span<const std::uint8_t> data, std::size_t& pos)
    {
        // RFC 9204 §4.4.3 forbids a zero increment — reject before it does anything.
        const auto SIZE = shared_codec::raw::Atom<UInt, Width>{}.decode_int(data, pos, 6U);
        if (SIZE.value() == 0) {
            throw error::http::InvalidIndexError{SIZE.value()};
        }

        // A peer can't claim credit for more inserts than this side's table has
        // actually made — bound-check before applying.
        UInt max_increment = m_decoding_table->insert_count() - m_known_received_count;
        if (SIZE.value() > max_increment) {
            throw error::http::CompressionError{
                "Insert Count Increment exceeds unacknowledged insertion count"
            };
        }

        m_known_received_count += SIZE.value();
    }

    /* Request / Response stream! */

    // Encode

    // The pattern is 1Txxxxxx
    /**
     * @brief Emits an Indexed Field Line (RFC 9204 §4.5.2).
     * @tparam Out output iterator over `std::uint8_t`.
     * @param idx index of the field, in the table `is_static` selects.
     * @param is_static true sets the T-bit and addresses the static table.
     * @param out sink for the field line bytes.
     * @warning Body calls `idx.value()` on a `UInt`; callers also pass a `base`.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_indexed_field(UInt idx, bool is_static, Out out)
    {
        // Prefix is 1 (0x80), and T is the 7th bit (0x40)
        auto prefix = shared_codec::PrefixHelper::HPACK_INDEXED_FIELD;
        // Set the T-bit if it's a static entry.
        if (is_static) {
            prefix |= 0x40;
        }

        // We use a 5-bit prefix length because bits 3-7 are used for the integer value.
        shared_codec::raw::Atom<UInt, Width>{}.encode_int(idx, 6U, prefix, out);

        // Resolve the fully-indexed field and add it to the outgoing field list.
        add_field(m_encoding_table->at<>(idx.value()));
    }

    // The pattern is 0001xxxx
    /**
     * @brief Emits a Post-Base Indexed Field Line (RFC 9204 §4.5.3).
     * @tparam Out output iterator over `std::uint8_t`.
     * @param idx post-base index of the field.
     * @param out sink for the field line bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_post_base_indexed_field(UInt idx, Out out)
    {
        // We use a 4-bit prefix length because bits 4-7 are used for the integer value.
        shared_codec::raw::Atom<UInt, Width>{}.encode_int(
            idx,
            4U,
            shared_codec::PrefixHelper::QPACK_POST_BASE_INDEXED_FIELD,
            out
        );

        // Resolve using post-base interpretation and add to the outgoing field list.
        add_field(m_encoding_table->at<true>(idx.value()));
    }

    // The pattern is 01NTxxxx
    /**
     * @brief Emits a Literal Field Line with Name Reference (RFC 9204 §4.5.4).
     * @tparam Out output iterator over `std::uint8_t`.
     * @param idx index of the name, in the table `is_static` selects.
     * @param value literal value to encode.
     * @param is_static true sets the T-bit and addresses the static table.
     * @param is_never_indexed true sets the N-bit for sensitive values.
     * @param out sink for the field line bytes.
     * @warning Body calls `idx.value()` and `idx.is_static()` on a plain `UInt`.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_indexed_name(
        UInt idx,
        std::string_view value,
        bool is_static,
        bool is_never_indexed,
        Out out
    )
    {
        // Prefix is 1 (0x40), and N is the 6th bit (0x20), and T is the 5th bit (0x10)
        auto prefix = shared_codec::PrefixHelper::QPACK_INDEXED_NAME;
        // Set the N-bit if the filed can never be indexd.
        if (is_never_indexed) {
            prefix |= 0x20;
        }
        // Set the T-bit if it's a static entry.
        if (is_static) {
            prefix |= 0x10;
        }

        // We use a 4-bit prefix length because bits 4-7 are used for the integer value.
        shared_codec::raw::Atom<UInt, Width>{}.encode_int(idx, 4U, prefix, out);
        // Value goes out as a literal string right after the index.
        shared_codec::raw::Atom<UInt, Width>{}.encode_string(m_huffman, value, out);


        // Mirrors HPACK's incremental-indexing behavior — cache the resolved pair too.
        push_helper<false, true>(idx.value(), value, idx.is_static(), 0);
    }

    // The pattern is 0000Nxxx
    /**
     * @brief Emits a Literal Field Line with Post-Base Name Reference.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param idx post-base index of the name.
     * @param value literal value to encode.
     * @param is_never_indexed true sets the N-bit for sensitive values.
     * @param out sink for the field line bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_post_base_indexed_name(
        UInt idx,
        std::string_view value,
        bool is_never_indexed,
        Out out
    )
    {
        // Prefix is 4 bits (0x00), and N is the 4th bit (0x08)
        auto prefix = shared_codec::PrefixHelper::QPACK_POST_BASE_INDEXED_NAME;
        // Set the N-bit if the filed can never be indexd.
        if (is_never_indexed) {
            prefix |= 0x08;
        }

        // We use a 5-bit prefix length because bits 5-7 are used for the integer value.
        shared_codec::raw::Atom<UInt, Width>{}.encode_int(idx, 3U, prefix, out);
        // Value goes out as a literal string right after the index.
        shared_codec::raw::Atom<UInt, Width>{}.encode_string(m_huffman, value, out);


        // Post-base interpretation forwarded through so the cache stays consistent
        // with how this field actually got addressed on the wire.
        push_helper<false, true, true>(idx.value(), value, idx.is_static(), 0);
    }

    // The pattern is 001NHxxx
    /**
     * @brief Emits a Literal Field Line with a literal name.
     * @tparam Out output iterator over `std::uint8_t`.
     * @param name literal name to encode.
     * @param value literal value to encode.
     * @param is_never_indexed true sets the N-bit for sensitive values.
     * @param out sink for the field line bytes.
     */
    template<std::output_iterator<std::uint8_t> Out>
    void encode_new_field(
        std::string_view name,
        std::string_view value,
        bool is_never_indexed,
        Out out
    )
    {
        // Prefix is 1 (0x20), and N is the 5th bit (0x10)
        auto prefix = shared_codec::PrefixHelper::QPACK_NEW_FIELD;
        // Set the N-bit if the filed can never be indexd.
        if (is_never_indexed) {
            prefix |= 0x10;
        }

        // We use a 5-bit prefix length because bits 5-7 are used for the integer value.
        shared_codec::raw::Atom<UInt, Width>{}.encode_string(m_huffman, name, out, 3U);
        shared_codec::raw::Atom<UInt, Width>{}.encode_string(m_huffman, value, out);

        // Fresh pair — index it for reuse by later field sections.
        push_helper_new_entry<false, true>(name, value);
    }

    // Decode

    // The pattern is 1Txxxxxx
    /**
     * @brief Decodes an Indexed Field Line into the pending list.
     * @param data field line bytes.
     * @param pos cursor advanced past the field line.
     * @param base Base value used to resolve dynamic indices.
     * @throws error::http::InvalidIndexError if the decoded index is 0.
     */
    void decode_indexed_field(
        std::span<const std::uint8_t> data,
        std::size_t& pos,
        std::size_t base
    )
    {
        // Decode the index (T-bit carried on IDX) and reject the never-valid 0.
        const auto IDX =
            shared_codec::raw::Atom<UInt, Width>{}.template decode_int<1>(data, pos, 6U);
        if (IDX.value() == 0) {
            throw error::http::InvalidIndexError{IDX.value()};
        }

        // Resolve against Base and append straight to the output field list.
        add_field(m_decoding_table->at<>(IDX.value(), IDX.is_static(), base));
    }

    // The pattern is 0001xxxx
    /**
     * @brief Decodes a Post-Base Indexed Field Line.
     * @param data field line bytes.
     * @param pos cursor advanced past the field line.
     * @param base Base value the post-base index counts from.
     * @throws error::http::InvalidIndexError if the decoded index is 0.
     */
    void decode_post_base_indexed_field(
        std::span<const std::uint8_t> data,
        std::size_t& pos,
        std::size_t base
    )
    {
        // Decode the post-base index and reject the never-valid 0.
        const auto IDX =
            shared_codec::raw::Atom<UInt, Width>{}.template decode_int<1>(data, pos, 4U);
        if (IDX.value() == 0) {
            throw error::http::InvalidIndexError{IDX.value()};
        }

        // Resolve counting forward from Base, then append to the output list.
        add_field(m_decoding_table->at<true>(IDX.value(), IDX.is_static(), base));
    }

    // The pattern is 01NTxxxx
    /**
     * @brief Decodes a Literal Field Line with a name reference.
     * @param data field line bytes.
     * @param pos cursor advanced past the field line.
     * @param base Base value used to resolve dynamic name indices.
     */
    void decode_indexed_name(std::span<const std::uint8_t> data, std::size_t& pos, std::size_t base)
    {
        // Table-indexed name, literal value right after it.
        const auto IDX =
            shared_codec::raw::Atom<UInt, Width>{}.template decode_int<2>(data, pos, 4U);
        const auto VALUE =
            shared_codec::raw::Atom<UInt, Width>{}.decode_string(m_huffman, data, pos);

        // Default template args — decoder side, not cached into the table.
        push_helper<>(IDX, VALUE, IDX.is_static(), base);
    }

    // The pattern is 0000Nxxx
    /**
     * @brief Decodes a Literal Field Line with a post-base name reference.
     * @param data field line bytes.
     * @param pos cursor advanced past the field line.
     * @param base Base value the post-base name index counts from.
     */
    void decode_post_base_indexed_name(
        std::span<const std::uint8_t> data,
        std::size_t& pos,
        std::size_t base
    )
    {
        // Post-base-indexed name, literal value right after it.
        const auto IDX =
            shared_codec::raw::Atom<UInt, Width>{}.template decode_int<1>(data, pos, 3U);
        const auto VALUE =
            shared_codec::raw::Atom<UInt, Width>{}.decode_string(m_huffman, data, pos);

        // Post-base interpretation forwarded through to the table lookup.
        push_helper<true, false, true>(IDX, VALUE, IDX.is_static(), base);
    }

    // The pattern is 001NHxxx
    /**
     * @brief Decodes a Literal Field Line with a literal name.
     * @param data field line bytes.
     * @param pos cursor advanced past the field line.
     * @throws error::http::EmptyNameError if the decoded name is empty.
     */
    void decode_new_field(std::span<const std::uint8_t> data, std::size_t& pos)
    {
        // Both name and value arrive as fresh literals.
        const auto NAME =
            shared_codec::raw::Atom<UInt, Width>{}.decode_string(m_huffman, data, pos, 3U);
        const auto VALUE =
            shared_codec::raw::Atom<UInt, Width>{}.decode_string(m_huffman, data, pos);

        // Default template args — decoder side, not cached into the table.
        push_helper_new_entry<>(NAME, VALUE);
    }

    std::shared_ptr<QPackTable> m_decoding_table;
    std::shared_ptr<QPackTable> m_encoding_table;
    shared_codec::huffman::Huffman<> m_huffman;
    std::vector<std::shared_ptr<interfaces::io::HeaderField<>>> m_table;
    UInt m_known_received_count;
    std::shared_ptr<interfaces::io::HeaderField<>> m_cookie_index;
};
} // namespace io::codec::qpack
