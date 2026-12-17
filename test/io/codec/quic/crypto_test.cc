#include <gtest/gtest.h>

import std;
import io_quic;

namespace quic::crypto::tests {


TEST(random_bytes, fills_the_whole_buffer_and_differs_between_calls)
{
        std::array<std::byte, 16> first{};
        std::array<std::byte, 16> second{};
        Crypto{}.random_bytes(first);
        Crypto{}.random_bytes(second);

        EXPECT_TRUE((not std::ranges::equal(first, second)));
    
}

TEST(generate_cid, template_overload_produces_the_requested_length)
{
        auto cid = Crypto{}.generate_cid<12>();
        EXPECT_TRUE((cid.len == 12));
    
}

TEST(generate_cid, runtime_length_overload_produces_the_requested_length)
{
        auto cid = Crypto{}.generate_cid(6);
        EXPECT_TRUE((cid.len == 6));
    
}

TEST(generate_cid, two_generated_CIDs_differ)
{
        auto first = Crypto{}.generate_cid<CID_DEFAULT_LEN>();
        auto second = Crypto{}.generate_cid<CID_DEFAULT_LEN>();
        EXPECT_TRUE((not(first == second)));
    
}

} // namespace quic::crypto::tests
