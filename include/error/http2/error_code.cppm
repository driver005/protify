export module error:http2_error_code;

import std;

export namespace io::error::http {

// HTTP/2 Error Codes as defined in RFC 9113
enum class Http2ErrorCode : std::uint8_t
{
    // The condition is not a result of an error; used for graceful shutdown [2].
    NO_ERROR_CODE = 0x00,

    // Unspecific protocol error; used when a more specific code is not available [2].
    PROTOCOL_ERROR = 0x01,

    // The endpoint encountered an unexpected internal error [2].
    INTERNAL_ERROR = 0x02,

    // The peer violated the flow-control protocol [2].
    FLOW_CONTROL_ERROR = 0x03,

    // A SETTINGS frame was sent but not acknowledged in a timely manner [3].
    SETTINGS_TIMEOUT = 0x04,

    // A frame was received after a stream was already half-closed [3].
    STREAM_CLOSED = 0x05,

    // A frame was received with an invalid size [3].
    FRAME_SIZE_ERROR = 0x06,

    // The stream was refused prior to any application processing [3].
    REFUSED_STREAM = 0x07,

    // The stream is no longer needed [3].
    CANCEL = 0x08,

    // The compression context for the connection could not be maintained [4].
    COMPRESSION_ERROR = 0x09,

    // The connection for a CONNECT request was reset or abnormally closed [4].
    CONNECT_ERROR = 0x0A,

    // The peer is exhibiting behavior that might be generating excessive load [4].
    ENHANCE_YOUR_CALM = 0x0B,

    // The underlying transport does not meet minimum security requirements [4].
    INADEQUATE_SECURITY = 0x0C,

    // The endpoint requires that HTTP/1.1 be used instead of HTTP/2 [5].
    HTTP_1_1_REQUIRED = 0x0D
};


} // namespace io::error::http

export template<>
class std::formatter<io::error::http::Http2ErrorCode>
{
public:
    /**
     * @brief Parses the format spec for `Http2ErrorCode`; there is none to parse.
     * @param ctx the format parse context.
     * @return iterator to the unconsumed start of the spec.
     */
    static constexpr auto parse(std::format_parse_context& ctx)
    {
        return ctx.begin();
    }

    /**
     * @brief Formats a code as its RFC 9113 name, falling back to `UNKNOWN`.
     * @tparam FormatContext the format context type, deduced by `std::format`.
     * @param error_code the error code to format.
     * @param ctx the format context to write into.
     * @return output iterator past the written name.
     */
    template<typename FormatContext>
    auto format(io::error::http::Http2ErrorCode error_code, FormatContext& ctx) const
    {
        using enum io::error::http::Http2ErrorCode;
        std::string_view name;
        // Every enumerator maps to its own literal name; anything unmatched falls to "UNKNOWN"
        // down in the default case below.
        switch (error_code) {
            case NO_ERROR_CODE:
                {
                    name = "NO_ERROR_CODE";
                    break;
                }
            case PROTOCOL_ERROR:
                {
                    name = "PROTOCOL_ERROR";
                    break;
                }
            case INTERNAL_ERROR:
                {
                    name = "INTERNAL_ERROR";
                    break;
                }
            case FLOW_CONTROL_ERROR:
                {
                    name = "FLOW_CONTROL_ERROR";
                    break;
                }
            case SETTINGS_TIMEOUT:
                {
                    name = "SETTINGS_TIMEOUT";
                    break;
                }
            case STREAM_CLOSED:
                {
                    name = "STREAM_CLOSED";
                    break;
                }
            case FRAME_SIZE_ERROR:
                {
                    name = "FRAME_SIZE_ERROR";
                    break;
                }
            case REFUSED_STREAM:
                {
                    name = "REFUSED_STREAM";
                    break;
                }
            case CANCEL:
                {
                    name = "CANCEL";
                    break;
                }
            case COMPRESSION_ERROR:
                {
                    name = "COMPRESSION_ERROR";
                    break;
                }
            case CONNECT_ERROR:
                {
                    name = "CONNECT_ERROR";
                    break;
                }
            case ENHANCE_YOUR_CALM:
                {
                    name = "ENHANCE_YOUR_CALM";
                    break;
                }
            case INADEQUATE_SECURITY:
                {
                    name = "INADEQUATE_SECURITY";
                    break;
                }
            case HTTP_1_1_REQUIRED:
                {
                    name = "HTTP_1_1_REQUIRED";
                    break;
                }
            default:
                {
                    name = "UNKNOWN";
                    break;
                }
        }
        return std::format_to(ctx.out(), "{}", name);
    }
};
