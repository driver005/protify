#include <gtest/gtest.h>

import std;
import interfaces;

using namespace interfaces;

TEST(IOtelProvider, TracerProviderDefaultsToNull)
{
    IOtelProvider provider;
    EXPECT_EQ(provider.get_tracer_provider(), nullptr);
}

TEST(IOtelProvider, MeterProviderDefaultsToNull)
{
    IOtelProvider provider;
    EXPECT_EQ(provider.get_meter_provider(), nullptr);
}

TEST(IOtelProvider, LogProviderDefaultsToNull)
{
    IOtelProvider provider;
    EXPECT_EQ(provider.get_log_provider(), nullptr);
}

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
