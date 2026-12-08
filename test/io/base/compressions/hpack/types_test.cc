#include <gtest/gtest.h>

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::codec::hpack::tests {


TEST(policy_for, sensitive_headers_get_NEVER_INDEXED)
{
        EXPECT_TRUE((HeaderPolicy::for_name("authorization") == EncodePolicy::NEVER_INDEXED));
        EXPECT_TRUE((HeaderPolicy::for_name("proxy-authorization") == EncodePolicy::NEVER_INDEXED));
        EXPECT_TRUE((HeaderPolicy::for_name("cookie") == EncodePolicy::NEVER_INDEXED));
        EXPECT_TRUE((HeaderPolicy::for_name("set-cookie") == EncodePolicy::NEVER_INDEXED));
    
}

TEST(policy_for, ordinary_headers_default_to_WITH_INDEXING)
{
        EXPECT_TRUE((HeaderPolicy::for_name("content-type") == EncodePolicy::WITH_INDEXING));
        EXPECT_TRUE((HeaderPolicy::for_name("") == EncodePolicy::WITH_INDEXING));
    
}

} // namespace io::codec::hpack::tests
