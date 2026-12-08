#include <gtest/gtest.h>

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::codec::hpack::tests {


// Minimal decode target: HpackDecoderAdapter is templated on Target purely so it can be
// unit-tested without pulling in a real io_layer_http2 request (which imports this module,
// so a real one would be circular).
class FakeHeaderTarget
{
public:
    void add_header(std::string_view name, std::string_view value)
    {
        m_headers.emplace_back(std::string(name), std::string(value));
    }

    void add_header(interfaces::io::types::Token token, std::string_view value)
    {
        add_header(interfaces::io::types::TokenCodec::to_string(token), value);
    }

    [[nodiscard]] const std::vector<std::pair<std::string, std::string>>&
    get_headers() const noexcept
    {
        return m_headers;
    }

private:
    std::vector<std::pair<std::string, std::string>> m_headers;
};

using TestDecoder = HpackDecoderAdapter<std::uint32_t, 4, FakeHeaderTarget>;

TEST(HpackEncoder, encodes_an_already_known_static_header_as_a_single_Indexed_Field_byte)
{
        HPackTable table;
        std::vector<interfaces::io::HeaderEntry> headers{
            std::make_shared<interfaces::io::HeaderField<true>>(
                interfaces::io::types::Token::METHOD,
                "GET"
            )
        };
        std::vector<std::byte> encoded;

        HpackEncoder<std::uint32_t, 4> encoder{
            table,
            headers,
            16'384,
            [&](std::span<const std::byte> chunk, HpackFlushReason)
            {
                encoded.insert(encoded.end(), chunk.begin(), chunk.end());
            }
        };
        encoder();

        EXPECT_TRUE((encoded.size() == 1U));
        // Comparing via std::to_integer keeps this a plain integer comparison instead of
        // relying on a diagnostic printer for std::byte.
        EXPECT_TRUE((std::to_integer<int>(encoded[0]) == 0x82));
    
}

TEST(HpackEncoder, encoding_a_fresh_literal_header_inserts_it_into_the_dynamic_table)
{
        HPackTable table;
        std::vector<interfaces::io::HeaderEntry> headers{
            std::make_shared<interfaces::io::HeaderField<false>>("x-custom", "value1")
        };
        std::vector<std::byte> encoded;

        HpackEncoder<std::uint32_t, 4> encoder{
            table,
            headers,
            16'384,
            [&](std::span<const std::byte> chunk, HpackFlushReason)
            {
                encoded.insert(encoded.end(), chunk.begin(), chunk.end());
            },
            false,
            false
        };
        encoder();

        EXPECT_TRUE((not encoded.empty()));
        EXPECT_TRUE((table.dynamic_count() == 1U));
    
}

TEST(HpackEncoder_HpackDecoderAdapter_round_trip, round_trips_a_repeated_header_through_encode_then_decode)
{
        HPackTable encode_table;
        HPackTable decode_table;

        std::vector<interfaces::io::HeaderEntry> headers{
            std::make_shared<interfaces::io::HeaderField<false>>("x-custom", "value1"),
            std::make_shared<interfaces::io::HeaderField<false>>("x-custom", "value1"),
        };
        std::vector<std::byte> encoded;

        HpackEncoder<std::uint32_t, 4> encoder{
            encode_table,
            headers,
            16'384,
            [&](std::span<const std::byte> chunk, HpackFlushReason)
            {
                encoded.insert(encoded.end(), chunk.begin(), chunk.end());
            },
            false,
            false
        };
        encoder();

        FakeHeaderTarget target;
        TestDecoder decoder{decode_table, target};
        std::size_t consumed = decoder(encoded);

        EXPECT_TRUE((consumed == encoded.size()));
        EXPECT_TRUE((target.get_headers().size() == 2U));
        EXPECT_TRUE((target.get_headers()[0].first == "x-custom"));
        EXPECT_TRUE((target.get_headers()[0].second == "value1"));
        EXPECT_TRUE((target.get_headers()[1].first == "x-custom"));
        EXPECT_TRUE((target.get_headers()[1].second == "value1"));
    
}

TEST(HpackEncoder_HpackDecoderAdapter_round_trip, round_trips_a_cookie_header_split_into_individual_crumbs)
{
        HPackTable encode_table;
        HPackTable decode_table;

        std::vector<interfaces::io::HeaderEntry> headers{
            std::make_shared<interfaces::io::HeaderField<true>>(
                interfaces::io::types::Token::COOKIE,
                "a=1; b=2"
            ),
        };
        std::vector<std::byte> encoded;

        HpackEncoder<std::uint32_t, 4> encoder{
            encode_table,
            headers,
            16'384,
            [&](std::span<const std::byte> chunk, HpackFlushReason)
            {
                encoded.insert(encoded.end(), chunk.begin(), chunk.end());
            },
            false,
            false
        };
        encoder();

        FakeHeaderTarget target;
        TestDecoder decoder{decode_table, target};
        std::ignore = decoder(encoded);

        EXPECT_TRUE((target.get_headers().size() == 2U));
        EXPECT_TRUE((target.get_headers()[0].first == "cookie"));
        EXPECT_TRUE((target.get_headers()[0].second == "a=1"));
        EXPECT_TRUE((target.get_headers()[1].first == "cookie"));
        EXPECT_TRUE((target.get_headers()[1].second == "b=2"));
    
}

TEST(HpackDecoderAdapter_error_paths, decoding_an_Indexed_Field_with_index_0_throws)
{
        HPackTable table;
        FakeHeaderTarget target;
        TestDecoder decoder{table, target};
        std::vector<std::byte> encoded{std::byte{0x80}};

        EXPECT_THROW(([&]
                {
                    std::ignore = decoder(encoded);
                }()), error::http::InvalidIndexError<std::uint32_t>);
    
}

TEST(HpackDecoderAdapter_error_paths, decoding_a_table_size_update_past_the_negotiated_max_throws)
{
        HPackTable table{100};
        FakeHeaderTarget target;
        TestDecoder decoder{table, target};

        auto size_range = 200U | shared_codec::lowlevel::EncodeIntAdaptor<std::uint32_t>{
                                     5U,
                                     shared_codec::PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE
                                 };
        std::vector<std::byte> encoded(size_range.begin(), size_range.end());

        EXPECT_THROW(([&]
                {
                    std::ignore = decoder(encoded);
                }()), error::http::TableSizeError);
    
}

TEST(HpackDecoderAdapter_error_paths, decoding_a_within_budget_table_size_update_resizes_the_table)
{
        HPackTable table{100};
        FakeHeaderTarget target;
        TestDecoder decoder{table, target};

        auto size_range = 20U | shared_codec::lowlevel::EncodeIntAdaptor<std::uint32_t>{
                                    5U,
                                    shared_codec::PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE
                                };
        std::vector<std::byte> encoded(size_range.begin(), size_range.end());
        std::ignore = decoder(encoded);

        EXPECT_TRUE((table.max_size() == 20U));
    
}

TEST(HpackTableSizeUpdateAdaptor, resizes_the_table_and_emits_the_matching_wire_bytes)
{
        HPackTable table;
        auto encoded_range = 20U | HpackTableSizeUpdateAdaptor<std::uint32_t>{table};
        std::vector<std::byte> encoded(encoded_range.begin(), encoded_range.end());

        EXPECT_TRUE((table.max_size() == 20U));
        EXPECT_TRUE((encoded.size() == 1U));
        EXPECT_TRUE((std::to_integer<int>(encoded[0]) == 0x34));
    
}

} // namespace io::codec::hpack::tests
