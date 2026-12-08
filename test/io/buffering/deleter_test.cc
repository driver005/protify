#include <gtest/gtest.h>

import std;
import io_buffering;

namespace io::buffering::tests {


TEST(Deleter, default_constructed_deleter_is_empty)
{
        Deleter deleter;
        EXPECT_TRUE((deleter.empty()));
        EXPECT_TRUE((deleter.use_count() == 0));
    
}

TEST(Deleter, wrapping_an_action_starts_at_ref_count_1_and_fires_exactly_once_on_final_release)
{
        int fire_count = 0;
        {
            Deleter deleter(
                [&fire_count]
                {
                    ++fire_count;
                }
            );
            EXPECT_TRUE((not deleter.empty()));
            EXPECT_TRUE((deleter.use_count() == 1));
            EXPECT_TRUE((fire_count == 0));
        }
        EXPECT_TRUE((fire_count == 1));
    
}

TEST(Deleter, copying_shares_one_action_and_bumps_the_ref_count)
{
        int fire_count = 0;
        Deleter first(
            [&fire_count]
            {
                ++fire_count;
            }
        );
        {
            Deleter second = first;
            EXPECT_TRUE((first.use_count() == 2));
            EXPECT_TRUE((second.use_count() == 2));
        }
        EXPECT_TRUE((fire_count == 0)); // second's destruction only dropped the count, didn't fire
        EXPECT_TRUE((first.use_count() == 1));
    
}

TEST(Deleter, move_steals_ownership_without_firing_the_action)
{
        int fire_count = 0;
        Deleter first(
            [&fire_count]
            {
                ++fire_count;
            }
        );
        Deleter second = std::move(first);

        EXPECT_TRUE((first.empty()));
        EXPECT_TRUE((not second.empty()));
        EXPECT_TRUE((second.use_count() == 1));
        EXPECT_TRUE((fire_count == 0));
    
}

} // namespace io::buffering::tests
