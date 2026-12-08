#include <gtest/gtest.h>

import std;
import interfaces;

using namespace interfaces::io;

TEST(IRequest, CtorStoresStreamIdAndZeroTimeout)
{
    IRequest request{3};

    EXPECT_EQ(request.get_stream_id(), 3);
    EXPECT_EQ(request.get_timeout(), std::chrono::milliseconds::zero());
}

TEST(IRequest, DefaultCtorStartsAtStreamIdZero)
{
    IRequest request;

    EXPECT_EQ(request.get_stream_id(), 0);
}

TEST(IRequest, SettersOverwriteStoredValues)
{
    IRequest request{1};
    request.set_stream_id(9);
    request.set_timeout(std::chrono::milliseconds{500});

    EXPECT_EQ(request.get_stream_id(), 9);
    EXPECT_EQ(request.get_timeout(), std::chrono::milliseconds{500});
}
