#include <gtest/gtest.h>

#ifdef SIZE_MAX
#undef SIZE_MAX
#endif

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::codec::qpack::tests {


TEST(QPackTable_defaults, starts_with_zero_capacity_and_no_dynamic_entries_by_default)
{
        QPackTable table;

        EXPECT_TRUE((table.dynamic_count() == 0));
        EXPECT_TRUE((table.used() == 0));
        EXPECT_TRUE((table.insert_count() == 0));
        EXPECT_TRUE((table.max_size() == 0));
    
}

TEST(QPackTable_static_lookups, operator_resolves_a_static_table_index)
{
        QPackTable table;
        auto field = table.operator[]<false, true>(17);

        EXPECT_TRUE((field.has_value()));
        EXPECT_TRUE(((*field)->get_name() == interfaces::io::types::Token::METHOD));
        EXPECT_TRUE(((*field)->get_value() == "GET"));
    
}

TEST(QPackTable_static_lookups, operator_returns_nullopt_for_a_static_index_past_the_table)
{
        QPackTable table;
        auto field = table.operator[]<false, true>(9'999);

        EXPECT_TRUE((not field.has_value()));
    
}

TEST(QPackTable_static_lookups, at_resolves_a_static_table_index)
{
        QPackTable table;
        auto field = table.at<false, true>(17);

        EXPECT_TRUE((field->get_value() == "GET"));
    
}

TEST(QPackTable_static_lookups, at_throws_for_a_static_index_past_the_table)
{
        QPackTable table;
        EXPECT_THROW(([&]
                {
                    [[maybe_unused]] auto field = table.at<false, true>(9'999);
                }()), std::out_of_range);
    
}

TEST(QPackTable_dynamic_inserts, inserting_a_name_value_pair_grows_the_table_and_returns_index_0_for_the_first_entry)
{
        QPackTable table{4'096};

        std::size_t idx = table.insert("x-custom", "value1");

        EXPECT_TRUE((idx == 0));
        EXPECT_TRUE((table.dynamic_count() == 1));
        EXPECT_TRUE((table.insert_count() == 1));
        EXPECT_TRUE((table.used() > 0));
    
}

TEST(QPackTable_dynamic_inserts, inserting_a_pre_built_field_works_too)
{
        QPackTable table{4'096};
        auto field = std::make_shared<interfaces::io::HeaderField<true>>(
            interfaces::io::types::Token::HOST,
            "example.com"
        );

        std::size_t idx = table.insert(field);

        EXPECT_TRUE((idx == 0));
        EXPECT_TRUE((table.dynamic_count() == 1));
    
}

TEST(QPackTable_dynamic_inserts, an_entry_too_big_for_the_table_s_budget_gets_evicted_immediately_and_reports_SIZE_MAX)
{
        QPackTable table{16};

        std::size_t idx = table.insert("a", "b");

        EXPECT_TRUE((idx == shared_codec::SIZE_MAX));
        EXPECT_TRUE((table.dynamic_count() == 0));
    
}

TEST(QPackTable_search, search_finds_a_static_full_match)
{
        QPackTable table;
        auto result = table.search("cache-control", "no-cache");

        EXPECT_TRUE((result.found()));
        EXPECT_TRUE((result.is_static()));
        EXPECT_TRUE((result.is_full_match()));
    
}

TEST(QPackTable_search, search_finds_a_dynamic_full_match_after_insert)
{
        QPackTable table{4'096};
        table.insert("x-custom", "value1");

        auto result = table.search("x-custom", "value1");

        EXPECT_TRUE((result.found()));
        EXPECT_TRUE((not result.is_static()));
        EXPECT_TRUE((result.is_full_match()));
    
}

TEST(QPackTable_search, search_falls_back_to_name_only_when_only_the_name_matches)
{
        QPackTable table{4'096};
        table.insert("x-custom", "value1");

        auto result = table.search("x-custom", "different-value");

        EXPECT_TRUE((result.found()));
        EXPECT_TRUE((not result.is_full_match()));
    
}

TEST(QPackTable_search, search_reports_a_total_miss_as_not_found)
{
        QPackTable table;
        auto result = table.search("x-totally-unknown-header", "whatever");

        EXPECT_TRUE((not result.found()));
    
}

TEST(QPackTable_RIC_encode_decode, zero_RIC_encodes_and_decodes_to_zero)
{
        QPackTable table{4'096};

        EXPECT_TRUE((table.encode_ric(0) == 0));
        EXPECT_TRUE((table.decode_ric(0) == 0));
    
}

TEST(QPackTable_RIC_encode_decode, encode_ric_then_decode_ric_round_trips_a_small_insert_count)
{
        QPackTable table{4'096};
        table.insert("h1", "v1");
        table.insert("h2", "v2");
        table.insert("h3", "v3");

        std::size_t ric = table.insert_count();
        std::size_t encoded = table.encode_ric(ric);

        EXPECT_TRUE((table.decode_ric(encoded) == ric));
    
}

TEST(QPackTable_RIC_encode_decode, is_ready_reflects_whether_the_decoder_has_caught_up_to_a_RIC)
{
        QPackTable table{4'096};
        table.insert("h1", "v1");

        EXPECT_TRUE((table.is_ready(1)));
        EXPECT_TRUE((not table.is_ready(2)));
    
}

TEST(QPackTable_resizing, set_max_size_evicts_oldest_entries_until_usage_fits)
{
        QPackTable table{4'096};
        table.insert("h1", "v1");
        table.insert("h2", "v2");
        table.insert("h3", "v3");

        EXPECT_TRUE((table.dynamic_count() == 3));

        table.set_max_size(0);

        EXPECT_TRUE((table.dynamic_count() == 0));
        EXPECT_TRUE((table.used() == 0));
        EXPECT_TRUE((table.max_size() == 0));
    
}

} // namespace io::codec::qpack::tests
