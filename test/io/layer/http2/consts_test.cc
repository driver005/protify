#include <gtest/gtest.h>

import std;
import io_layer_http2;
import io_types;
import io_buffering;
import shared;
import error;
import interfaces;
import io_base_compressions;

namespace io::layer::http2::tests {


TEST(http2_consts, HEADER_SIZE_is_the_fixed_9_byte_HTTP_2_frame_header)
{
        EXPECT_TRUE((HEADER_SIZE == 9));
    
}

TEST(http2_consts, HTTP2_CONNECTION_PREFACE_spells_out_the_RFC_9113_magic_string)
{
        constexpr std::string_view EXPECTED = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";

        EXPECT_TRUE((HTTP2_CONNECTION_PREFACE.size() == 24));
        EXPECT_TRUE((HTTP2_CONNECTION_PREFACE.size() == EXPECTED.size()));

        bool matches = true;
        for (std::size_t i = 0; i < HTTP2_CONNECTION_PREFACE.size(); ++i) {
            if (HTTP2_CONNECTION_PREFACE[i] != static_cast<std::byte>(EXPECTED[i])) {
                matches = false;
                break;
            }
        }
        EXPECT_TRUE((matches));
    
}

TEST(http2_consts, window_stream_table_frame_size_limits_match_RFC_9113_defaults)
{
        EXPECT_TRUE((DEFAULT_INITIAL_WINDOW_SIZE == 65'535U));
        EXPECT_TRUE((MAX_INITIAL_WINDOW_SIZE == 2'147'483'647U));
        EXPECT_TRUE((MAX_CONNECTED_STREAMS == 2'147'483'647U));
        EXPECT_TRUE((DEFAULT_HEADER_TABLE_SIZE == 4'096U));
        EXPECT_TRUE((MIN_FRAME_SIZE == 16'384U));
        EXPECT_TRUE((MAX_FRAME_SIZE == 16'777'215U));
    
}

} // namespace io::layer::http2::tests
