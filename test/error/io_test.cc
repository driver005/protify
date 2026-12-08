#include <gtest/gtest.h>

import std;
import error;

using namespace io::error::http;

TEST(Http2ErrorCode, FromCodeRoundTripsEveryKnownRfc9113Code)
{
    EXPECT_EQ(Http2ErrorInfo::from_code(0x00), Http2ErrorCode::NO_ERROR_CODE);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x01), Http2ErrorCode::PROTOCOL_ERROR);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x02), Http2ErrorCode::INTERNAL_ERROR);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x03), Http2ErrorCode::FLOW_CONTROL_ERROR);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x04), Http2ErrorCode::SETTINGS_TIMEOUT);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x05), Http2ErrorCode::STREAM_CLOSED);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x06), Http2ErrorCode::FRAME_SIZE_ERROR);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x07), Http2ErrorCode::REFUSED_STREAM);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x08), Http2ErrorCode::CANCEL);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x09), Http2ErrorCode::COMPRESSION_ERROR);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x0A), Http2ErrorCode::CONNECT_ERROR);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x0B), Http2ErrorCode::ENHANCE_YOUR_CALM);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x0C), Http2ErrorCode::INADEQUATE_SECURITY);
    EXPECT_EQ(Http2ErrorInfo::from_code(0x0D), Http2ErrorCode::HTTP_1_1_REQUIRED);
}

TEST(Http2ErrorCode, FromCodeFallsBackToInternalError)
{
    EXPECT_EQ(Http2ErrorInfo::from_code(0xFF'FF'FF'FFU), Http2ErrorCode::INTERNAL_ERROR);
}

TEST(Http2Exception, CarriesErrorCodeAndMessage)
{
    Http2Exception error(Http2ErrorCode::PROTOCOL_ERROR, "boom");

    EXPECT_EQ(error.get_code(), Http2ErrorCode::PROTOCOL_ERROR);
    EXPECT_EQ(std::string_view(error.what()), "boom");
}

TEST(StreamError, CarriesStreamIdAndInheritedFields)
{
    StreamError error(7, Http2ErrorCode::CANCEL, "stream gone");

    EXPECT_EQ(error.get_stream_id(), 7);
    EXPECT_EQ(error.get_code(), Http2ErrorCode::CANCEL);
    EXPECT_EQ(std::string_view(error.what()), "stream gone");
}

TEST(ConnectionError, DefaultsLastStreamIdToMaxConnectedStreams)
{
    ConnectionError error(Http2ErrorCode::INTERNAL_ERROR, "down");

    EXPECT_EQ(error.get_last_stream_id(), MAX_CONNECTED_STREAMS);
    EXPECT_EQ(error.get_code(), Http2ErrorCode::INTERNAL_ERROR);
}

TEST(ConnectionError, AcceptsExplicitLastStreamId)
{
    ConnectionError error(Http2ErrorCode::FLOW_CONTROL_ERROR, "down", 42);

    EXPECT_EQ(error.get_last_stream_id(), 42);
}

TEST(DecodeError, WrapsGivenMessage)
{
    DecodeError error("bad decode");

    EXPECT_EQ(std::string_view(error.what()), "bad decode");
}

TEST(InvalidIndexError, CarriesIndexAndFormatsMessage)
{
    InvalidIndexError<> error(5);

    EXPECT_EQ(error.index(), 5);
    EXPECT_EQ(std::string_view(error.what()), "hpack: invalid index 5");
}

TEST(EmptyNameError, HasFixedMessage)
{
    EmptyNameError error;

    EXPECT_EQ(
        std::string_view(error.what()),
        "hpack: literal header field has empty name"
    );
}

TEST(TableSizeError, CarriesRequestedSizeAndLimit)
{
    TableSizeError error(100, 50);

    EXPECT_EQ(error.requested(), 100);
    EXPECT_EQ(error.limit(), 50);
    EXPECT_EQ(
        std::string_view(error.what()),
        "hpack: table size update 100 exceeds acknowledged limit 50"
    );
}

TEST(TruncatedDataError, HasFixedMessage)
{
    TruncatedDataError error;

    EXPECT_EQ(std::string_view(error.what()), "hpack: unexpected end of header block");
}

TEST(HuffmanDecodeError, WrapsGivenMessage)
{
    HuffmanDecodeError error("bad code");

    EXPECT_EQ(std::string_view(error.what()), "hpack: huffman error — bad code");
}

TEST(IntegerDecodeError, WrapsGivenMessage)
{
    IntegerDecodeError error("overflow");

    EXPECT_EQ(std::string_view(error.what()), "hpack: integer decode error — overflow");
}

TEST(StringDecodeError, WrapsGivenMessage)
{
    StringDecodeError error("bad string");

    EXPECT_EQ(std::string_view(error.what()), "hpack: string decode error — bad string");
}

TEST(CompressionError, WrapsGivenMessage)
{
    CompressionError error("context lost");

    EXPECT_EQ(std::string_view(error.what()), "context lost");
}

TEST(Http2ErrorCodeFormatter, FormatsKnownCodes)
{
    EXPECT_EQ(std::format("{}", Http2ErrorCode::PROTOCOL_ERROR), "PROTOCOL_ERROR");
    EXPECT_EQ(std::format("{}", Http2ErrorCode::HTTP_1_1_REQUIRED), "HTTP_1_1_REQUIRED");
}

TEST(Http2ErrorCodeFormatter, FormatsUnknownValue)
{
    auto bogus = static_cast<Http2ErrorCode>(0xFF);
    EXPECT_EQ(std::format("{}", bogus), "UNKNOWN");
}
