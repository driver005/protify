#include <gtest/gtest.h>

import std;
import io_base_compressions;
import error;
import interfaces;

namespace io::codec::qpack::tests {


TEST(policy_for, sensitive_headers_get_flagged_never_indexed)
{
        EXPECT_TRUE((HeaderPolicy::for_name("authorization") == EncodePolicy::NEVER_INDEXED));
        EXPECT_TRUE((HeaderPolicy::for_name("proxy-authorization") == EncodePolicy::NEVER_INDEXED));
        EXPECT_TRUE((HeaderPolicy::for_name("cookie") == EncodePolicy::NEVER_INDEXED));
        EXPECT_TRUE((HeaderPolicy::for_name("set-cookie") == EncodePolicy::NEVER_INDEXED));
    
}

TEST(policy_for, ordinary_headers_are_free_to_be_indexed)
{
        EXPECT_TRUE((HeaderPolicy::for_name("content-type") == EncodePolicy::WITH_INDEXING));
        EXPECT_TRUE((HeaderPolicy::for_name("x-custom-header") == EncodePolicy::WITH_INDEXING));
    
}

TEST(policy_for, empty_name_is_not_flagged)
{
        EXPECT_TRUE((HeaderPolicy::for_name("") == EncodePolicy::WITH_INDEXING));
    
}

} // namespace io::codec::qpack::tests
