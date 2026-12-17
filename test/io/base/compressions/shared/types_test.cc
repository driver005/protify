#include <gtest/gtest.h>

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::shared_codec::tests {


TEST(SearchResult, default_ctor_is_not_found)
{
        SearchResult result;

        EXPECT_TRUE((not result.found()));
        EXPECT_TRUE((not static_cast<bool>(result)));
    
}

TEST(SearchResult, none_is_equivalent_to_the_default_ctor)
{
        EXPECT_TRUE((not SearchResult::none().found()));
    
}

TEST(SearchResult, packs_index_static_and_full_match_flags)
{
        SearchResult result{5, true, true};

        EXPECT_TRUE((result.found()));
        EXPECT_TRUE((result.is_static()));
        EXPECT_TRUE((result.is_full_match()));
        EXPECT_TRUE((result.index() == 5));
    
}

TEST(SearchResult, dynamic_name_only_result_has_both_flags_clear)
{
        SearchResult result{7};

        EXPECT_TRUE((result.found()));
        EXPECT_TRUE((not result.is_static()));
        EXPECT_TRUE((not result.is_full_match()));
        EXPECT_TRUE((result.index() == 7));
    
}

TEST(DecodeIntResult, stores_value_and_consumed_byte_count)
{
        DecodeIntResult<std::uint32_t> result{42U, 0x00, 3};

        EXPECT_TRUE((result.value() == 42U));
        EXPECT_TRUE((result.consumed() == 3U));
    
}

TEST(DecodeIntResult, is_never_indexed_reflects_bit_0x02)
{
        DecodeIntResult<std::uint32_t> flagged{1U, 0x02};
        DecodeIntResult<std::uint32_t> clear{1U, 0x00};

        EXPECT_TRUE((flagged.is_never_indexed()));
        EXPECT_TRUE((not clear.is_never_indexed()));
    
}

TEST(DecodeIntResult, is_static_reflects_bit_0x01)
{
        DecodeIntResult<std::uint32_t> flagged{1U, 0x01};
        DecodeIntResult<std::uint32_t> clear{1U, 0x00};

        EXPECT_TRUE((flagged.is_static()));
        EXPECT_TRUE((not clear.is_static()));
    
}

TEST(detect_representation_hpack, classifies_each_priority_ordered_pattern)
{
        EXPECT_TRUE((PrefixDetector{}.hpack(0x80) == PrefixHelper::HPACK_INDEXED_FIELD));
        EXPECT_TRUE((PrefixDetector{}.hpack(0x40) == PrefixHelper::HPACK_LITERAL_WITH_INDEXING));
        EXPECT_TRUE((PrefixDetector{}.hpack(0x20) == PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE));
        EXPECT_TRUE((PrefixDetector{}.hpack(0x10) == PrefixHelper::HPACK_LITERAL_NEVER_INDEXED));
        EXPECT_TRUE((PrefixDetector{}.hpack(0x00) == PrefixHelper::HPACK_LITERAL_WITHOUT_INDEXING));
        EXPECT_TRUE((PrefixDetector{}.hpack(0x05) == PrefixHelper::HPACK_LITERAL_WITHOUT_INDEXING));
    
}

TEST(detect_representation_qpack_stream, classifies_each_unambiguous_priority_ordered_pattern)
{
        EXPECT_TRUE((PrefixDetector{}.qpack_stream(0x80) == PrefixHelper::QPACK_INDEXED_FIELD));
        EXPECT_TRUE((PrefixDetector{}.qpack_stream(0x40) == PrefixHelper::QPACK_INDEXED_NAME));
        EXPECT_TRUE((PrefixDetector{}.qpack_stream(0x20) == PrefixHelper::QPACK_NEW_FIELD));
        EXPECT_TRUE((PrefixDetector{}.qpack_stream(0x01) == PrefixHelper::QPACK_POST_BASE_INDEXED_FIELD));
    
}

TEST(detect_representation_qpack_stream, throws_on_an_unrecognized_pattern)
{
        EXPECT_THROW(([]
                {
                    [[maybe_unused]] auto result = PrefixDetector{}.qpack_stream(0x00);
                }()), error::http::DecodeError);
    
}

TEST(detect_representation_qpack_encoder, classifies_each_unambiguous_priority_ordered_pattern)
{
        EXPECT_TRUE((PrefixDetector{}.qpack_encoder(0x40) == PrefixHelper::QPACK_INSERT_LITERAL_NAME));
        EXPECT_TRUE((PrefixDetector{}.qpack_encoder(0x20) == PrefixHelper::QPACK_DYNAMIC_TABLE_SIZE_UPDATE));
    
}

TEST(detect_representation_qpack_encoder, throws_on_an_unrecognized_pattern)
{
        EXPECT_THROW(([]
                {
                    [[maybe_unused]] auto result = PrefixDetector{}.qpack_encoder(0x00);
                }()), error::http::DecodeError);
    
}

TEST(detect_representation_qpack_decoder, classifies_each_unambiguous_priority_ordered_pattern)
{
        EXPECT_TRUE((PrefixDetector{}.qpack_decoder(0x80) == PrefixHelper::QPACK_DEC_ACK));
        EXPECT_TRUE((PrefixDetector{}.qpack_decoder(0x40) == PrefixHelper::QPACK_DEC_STREAM_CANCELLATION));
    
}

TEST(detect_representation_qpack_decoder, throws_on_an_unrecognized_pattern)
{
        EXPECT_THROW(([]
                {
                    [[maybe_unused]] auto result = PrefixDetector{}.qpack_decoder(0x00);
                }()), error::http::DecodeError);
    
}

TEST(PrefixHelper_bitwise_operators, operator_combines_a_PrefixHelper_with_a_raw_byte)
{
        EXPECT_TRUE(((PrefixHelper::HPACK_LITERAL_NEVER_INDEXED | std::uint8_t{0x05}) == 0x15));
    
}

TEST(PrefixHelper_bitwise_operators, operator_masks_a_raw_byte_against_a_PrefixHelper)
{
        EXPECT_TRUE(((std::uint8_t{0xFF} & PrefixHelper::HPACK_DYNAMIC_TABLE_SIZE_UPDATE) == 0x20));
    
}

} // namespace io::shared_codec::tests
