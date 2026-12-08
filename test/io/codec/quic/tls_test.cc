#include <gtest/gtest.h>

import std;
import io_quic;

namespace quic::tls::tests {


TEST(TlsContext, default_constructed_context_is_invalid)
{
        TlsContext ctx;
        EXPECT_TRUE((not ctx.valid()));
        EXPECT_TRUE((ctx.get() == nullptr));
    
}

TEST(TlsContext, from_files_throws_when_the_cert_key_can_t_be_loaded)
{
        EXPECT_THROW(([]
                {
                    [[maybe_unused]] auto ctx =
                        TlsContext::from_files("/nonexistent/cert.pem", "/nonexistent/key.pem");
                }()), std::runtime_error);
    
}

} // namespace quic::tls::tests
