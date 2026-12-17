export module error:stream_error;

import std;
import :http2_error_code;
import :http2_exception;

export namespace io::error::http {

// Represents a Stream Error (Section 5.4.2) [3]
class StreamError : public Http2Exception
{
public:
    /**
     * @brief Builds a per-stream HTTP/2 failure (RFC 9113 §5.4.2).
     * @param stream_id the stream this error is scoped to.
     * @param code the HTTP/2 error code for this failure.
     * @param msg human-readable description.
     */
    StreamError(std::uint32_t stream_id, Http2ErrorCode code, const std::string& msg) :
        Http2Exception(code, msg),
        m_stream_id{stream_id}
    {
    }

    /**
     * @brief Gets the stream id this error is scoped to.
     * @return the affected stream's id.
     */
    [[nodiscard]] std::uint32_t get_stream_id() const
    {
        return m_stream_id;
    }

private:
    std::uint32_t m_stream_id;
};


} // namespace io::error::http
