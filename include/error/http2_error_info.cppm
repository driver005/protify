export module error:http2_error_info;

import std;
import :http2_error_code;

export namespace io::error::http {

struct Http2ErrorInfo
{
    [[nodiscard]] static constexpr Http2ErrorCode from_code(std::uint32_t code);
};

[[nodiscard]] constexpr Http2ErrorCode Http2ErrorInfo::from_code(std::uint32_t code)
{
    // Straight roundtrip for every known RFC 9113 code — the switch just validates `code`
    // actually maps to a real enumerator instead of blindly casting an arbitrary uint32.
    switch (code) {
        case std::to_underlying(Http2ErrorCode::NO_ERROR_CODE):
            return Http2ErrorCode::NO_ERROR_CODE;
        case std::to_underlying(Http2ErrorCode::PROTOCOL_ERROR):
            return Http2ErrorCode::PROTOCOL_ERROR;
        case std::to_underlying(Http2ErrorCode::INTERNAL_ERROR):
            return Http2ErrorCode::INTERNAL_ERROR;
        case std::to_underlying(Http2ErrorCode::FLOW_CONTROL_ERROR):
            return Http2ErrorCode::FLOW_CONTROL_ERROR;
        case std::to_underlying(Http2ErrorCode::SETTINGS_TIMEOUT):
            return Http2ErrorCode::SETTINGS_TIMEOUT;
        case std::to_underlying(Http2ErrorCode::STREAM_CLOSED):
            return Http2ErrorCode::STREAM_CLOSED;
        case std::to_underlying(Http2ErrorCode::FRAME_SIZE_ERROR):
            return Http2ErrorCode::FRAME_SIZE_ERROR;
        case std::to_underlying(Http2ErrorCode::REFUSED_STREAM):
            return Http2ErrorCode::REFUSED_STREAM;
        case std::to_underlying(Http2ErrorCode::CANCEL):
            return Http2ErrorCode::CANCEL;
        case std::to_underlying(Http2ErrorCode::COMPRESSION_ERROR):
            return Http2ErrorCode::COMPRESSION_ERROR;
        case std::to_underlying(Http2ErrorCode::CONNECT_ERROR):
            return Http2ErrorCode::CONNECT_ERROR;
        case std::to_underlying(Http2ErrorCode::ENHANCE_YOUR_CALM):
            return Http2ErrorCode::ENHANCE_YOUR_CALM;
        case std::to_underlying(Http2ErrorCode::INADEQUATE_SECURITY):
            return Http2ErrorCode::INADEQUATE_SECURITY;
        case std::to_underlying(Http2ErrorCode::HTTP_1_1_REQUIRED):
            return Http2ErrorCode::HTTP_1_1_REQUIRED;
        default:
            // Default to INTERNAL_ERROR for unknown codes
            return Http2ErrorCode::INTERNAL_ERROR;
    }
}


} // namespace io::error::http
