#include <gtest/gtest.h>

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::codec::hpack::tests {


TEST(HPackTable_static_lookups, index_0_is_always_invalid)
{
        HPackTable table;

        EXPECT_TRUE((not table[0].has_value()));
    
}

TEST(HPackTable_static_lookups, index_1_resolves_the_first_static_entry_authority)
{
        HPackTable table;
        auto entry = table[1];

        EXPECT_TRUE((entry.has_value()));
        auto field = std::get<std::shared_ptr<interfaces::io::HeaderField<true>>>(*entry);
        EXPECT_TRUE((field->get_name() == interfaces::io::types::Token::AUTHORITY));
        EXPECT_TRUE((field->get_value() == ""));
    
}

TEST(HPackTable_static_lookups, index_2_resolves_method_GET)
{
        HPackTable table;
        auto entry = table[2];

        EXPECT_TRUE((entry.has_value()));
        auto field = std::get<std::shared_ptr<interfaces::io::HeaderField<true>>>(*entry);
        EXPECT_TRUE((field->get_name() == interfaces::io::types::Token::METHOD));
        EXPECT_TRUE((field->get_value() == "GET"));
    
}

TEST(HPackTable_static_lookups, index_past_the_static_table_misses_on_an_empty_dynamic_table)
{
        HPackTable table;

        EXPECT_TRUE((not table[HPackStatic::STATIC_SIZE + 1].has_value()));
    
}

TEST(HPackTable_static_lookups, at_mirrors_operator_for_a_valid_index)
{
        HPackTable table;

        EXPECT_TRUE((std::get<std::shared_ptr<interfaces::io::HeaderField<true>>>(table.at(2))
                ->get_value() == "GET"));
    
}

TEST(HPackTable_static_lookups, at_throws_for_an_invalid_index)
{
        HPackTable table;

        EXPECT_THROW(([&]
                {
                    std::ignore = table.at(0);
                }()), std::out_of_range);
        EXPECT_THROW(([&]
                {
                    std::ignore = table.at(HPackStatic::STATIC_SIZE + 1);
                }()), std::out_of_range);
    
}

TEST(HPackTable_static_lookups, search_finds_a_static_full_match)
{
        HPackTable table;
        auto result = table.search("content-type", "");

        EXPECT_TRUE((result.found()));
        EXPECT_TRUE((result.is_static()));
        EXPECT_TRUE((result.is_full_match()));
        EXPECT_TRUE((result.index() == 31));
    
}

TEST(HPackTable_static_lookups, search_falls_back_to_a_static_name_only_match)
{
        HPackTable table;
        auto result = table.search("content-type", "text/html");

        EXPECT_TRUE((result.found()));
        EXPECT_TRUE((result.is_static()));
        EXPECT_TRUE((not result.is_full_match()));
        EXPECT_TRUE((result.index() == 31));
    
}

TEST(HPackTable_static_lookups, search_misses_entirely_for_an_unknown_header)
{
        HPackTable table;
        auto result = table.search("x-does-not-exist", "value");

        EXPECT_TRUE((not result.found()));
    
}

TEST(HPackTable_dynamic_inserts, insert_grows_the_dynamic_table_and_is_resolvable_at_its_unified_index)
{
        HPackTable table;
        std::size_t position = table.insert("x-custom", "value1");

        EXPECT_TRUE((position == 0U));
        EXPECT_TRUE((table.dynamic_count() == 1U));
        EXPECT_TRUE((table.current_size() == 8U + 6U + 32U));
        EXPECT_TRUE((table.total_entries() == HPackStatic::STATIC_SIZE + 1));

        auto entry = table[HPackStatic::STATIC_SIZE + 1 + position];
        EXPECT_TRUE((entry.has_value()));
        auto field = std::get<std::shared_ptr<interfaces::io::HeaderField<false>>>(*entry);
        EXPECT_TRUE((field->get_name() == "x-custom"));
        EXPECT_TRUE((field->get_value() == "value1"));
    
}

TEST(HPackTable_dynamic_inserts, insert_accepts_a_well_known_Token_name)
{
        HPackTable table;
        std::size_t position = table.insert(interfaces::io::types::Token::HOST, "example.com");

        auto entry = table[HPackStatic::STATIC_SIZE + 1 + position];
        auto field = std::get<std::shared_ptr<interfaces::io::HeaderField<true>>>(*entry);
        EXPECT_TRUE((field->get_name() == interfaces::io::types::Token::HOST));
        EXPECT_TRUE((field->get_value() == "example.com"));
    
}

TEST(HPackTable_dynamic_inserts, search_finds_a_dynamic_full_match_at_its_unified_index)
{
        HPackTable table;
        table.insert("x-custom", "value1");
        auto result = table.search("x-custom", "value1");

        EXPECT_TRUE((result.found()));
        EXPECT_TRUE((not result.is_static()));
        EXPECT_TRUE((result.is_full_match()));
        EXPECT_TRUE((result.index() == HPackStatic::STATIC_SIZE + 1));
    
}

TEST(HPackTable_dynamic_inserts, inserting_past_the_byte_budget_evicts_the_oldest_entry)
{
        HPackTable table{50};
        table.insert("k1", "v1"); // size 36, fits alone
        table.insert("k2", "v2"); // size 36, forces eviction of k1 (36+36 > 50)

        EXPECT_TRUE((table.dynamic_count() == 1U));
        EXPECT_TRUE((table.current_size() == 36U));
        EXPECT_TRUE((not table.search("k1", "v1").found()));
        EXPECT_TRUE((table.search("k2", "v2").found()));
    
}

TEST(HPackTable_dynamic_inserts, set_max_size_shrinks_the_table_evicting_down_to_fit)
{
        HPackTable table{100};
        table.insert("k1", "v1");
        table.insert("k2", "v2");
        EXPECT_TRUE((table.dynamic_count() == 2U));

        table.set_max_size(0);

        EXPECT_TRUE((table.max_size() == 0U));
        EXPECT_TRUE((table.dynamic_count() == 0U));
        EXPECT_TRUE((table.current_size() == 0U));
    
}

} // namespace io::codec::hpack::tests
