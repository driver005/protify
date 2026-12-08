#include <gtest/gtest.h>

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::shared_codec::table::tests {


TEST(DynamicTable, starts_empty)
{
        DynamicTable dyn_table;

        EXPECT_TRUE((dyn_table.get_size() == 0U));
        EXPECT_TRUE((dyn_table.get_current_size() == 0U));
        EXPECT_TRUE((dyn_table.get_insert_count() == 0U));
        EXPECT_TRUE((dyn_table.get_max_size() == 4'096U));
    
}

TEST(DynamicTable, custom_max_size_is_stored)
{
        DynamicTable dyn_table{100};
        EXPECT_TRUE((dyn_table.get_max_size() == 100U));
    
}

TEST(DynamicTable, insert_then_search_finds_a_full_match_and_a_name_only_match)
{
        DynamicTable dyn_table{10'000};
        dyn_table.insert("content-type", "text/plain");

        auto full = dyn_table.search_full_match("content-type", "text/plain");
        EXPECT_TRUE((full.found()));
        EXPECT_TRUE((full.is_full_match()));

        auto name_only = dyn_table.search_name_only("content-type");
        EXPECT_TRUE((name_only.found()));
        EXPECT_TRUE((not name_only.is_full_match()));

        EXPECT_TRUE((not dyn_table.search("missing", "value").found()));
    
}

TEST(DynamicTable, QPACK_generations_increase_monotonically_per_insert)
{
        DynamicTable dyn_table{10'000};

        EXPECT_TRUE((dyn_table.insert("a", "1") == 1U));
        EXPECT_TRUE((dyn_table.insert("b", "2") == 2U));
        EXPECT_TRUE((dyn_table.insert("c", "3") == 3U));
        EXPECT_TRUE((dyn_table.get_insert_count() == 3U));
    
}

TEST(DynamicTable, HPACK_indexing_returns_a_live_position_instead_of_a_raw_generation)
{
        DynamicTable dyn_table{10'000};

        EXPECT_TRUE(((dyn_table.insert<IndexCalculation::H_PACK>("a", "1")) == 0U));
        EXPECT_TRUE(((dyn_table.insert<IndexCalculation::H_PACK>("b", "2")) == 0U));
    
}

TEST(DynamicTable, eviction_removes_the_oldest_entries_once_the_byte_budget_is_exceeded)
{
        // Every entry here costs name.size() + value.size() + ENTRY_OVERHEAD(32) = 34 bytes.
        // A budget of 70 fits exactly two, so the third insert evicts the first.
        DynamicTable dyn_table{70};

        dyn_table.insert("a", "1");
        dyn_table.insert("b", "2");
        dyn_table.insert("c", "3");

        EXPECT_TRUE((dyn_table.get_size() == 2U));
        EXPECT_TRUE((dyn_table.get_current_size() == 68U));
        EXPECT_TRUE((dyn_table.get_insert_count() == 3U));

        EXPECT_TRUE((not dyn_table.search_full_match("a", "1").found()));
        EXPECT_TRUE((dyn_table.search_full_match("b", "2").found()));
        EXPECT_TRUE((dyn_table.search_full_match("c", "3").found()));
    
}

TEST(DynamicTable, at_positon_and_at_generation_locate_live_entries_nullopt_once_evicted)
{
        DynamicTable dyn_table{70};
        dyn_table.insert("a", "1");
        dyn_table.insert("b", "2");
        dyn_table.insert("c", "3"); // evicts "a" (generation 1)

        EXPECT_TRUE((not dyn_table.at_generation(1).has_value()));

        auto by_generation = dyn_table.at_generation(3);
        EXPECT_TRUE((by_generation.has_value()));
        EXPECT_TRUE((std::visit(
                [](const auto& field)
                {
                    return field->get_value();
                },
                *by_generation
            ) == std::string{"3"}));

        auto by_position = dyn_table.at_positon(0);
        EXPECT_TRUE((by_position.has_value()));
        EXPECT_TRUE((std::visit(
                [](const auto& field)
                {
                    return field->get_value();
                },
                *by_position
            ) == std::string{"3"}));

        EXPECT_TRUE((not dyn_table.at_positon(2).has_value()));
    
}

TEST(DynamicTable, set_max_size_shrinks_the_table_by_evicting_oldest_entries)
{
        DynamicTable dyn_table{70};
        dyn_table.insert("b", "2");
        dyn_table.insert("c", "3");
        EXPECT_TRUE((dyn_table.get_size() == 2U));

        dyn_table.set_max_size(40);

        EXPECT_TRUE((dyn_table.get_size() == 1U));
        EXPECT_TRUE((dyn_table.get_current_size() == 34U));
        EXPECT_TRUE((not dyn_table.search_full_match("b", "2").found()));
        EXPECT_TRUE((dyn_table.search_full_match("c", "3").found()));
    
}

TEST(DynamicTable, an_entry_bigger_than_the_whole_budget_evicts_everything_and_isn_t_inserted)
{
        DynamicTable dyn_table{10};

        EXPECT_TRUE((dyn_table.insert("x", "y") == 0U));
        EXPECT_TRUE((dyn_table.get_size() == 0U));
        EXPECT_TRUE((not dyn_table.search_full_match("x", "y").found()));
    
}

} // namespace io::shared_codec::table::tests
