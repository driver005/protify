#include <gtest/gtest.h>

import std;
import interfaces;

using namespace interfaces;

TEST(SpanContext, DefaultIsAllZeroIdsAndSampled)
{
    SpanContext ctx;
    EXPECT_TRUE(
        std::ranges::all_of(
            ctx.trace_id,
            [](std::byte val)
            {
                return val == std::byte{0};
            }
        )
    );
    EXPECT_TRUE(
        std::ranges::all_of(
            ctx.span_id,
            [](std::byte val)
            {
                return val == std::byte{0};
            }
        )
    );
    EXPECT_TRUE(
        std::ranges::all_of(
            ctx.parent_span_id,
            [](std::byte val)
            {
                return val == std::byte{0};
            }
        )
    );
    EXPECT_TRUE(ctx.sampled);
}
