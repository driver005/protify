export module error:connection_error;

import std;
import :http_consts;
import :http2_error_code;
import :http2_exception;

export namespace io::error::http {

// Represents a Connection Error (Section 5.4.1) [2]
class ConnectionError : public Http2Exception
{
public:
    /**
     * @brief Builds a connection-wide HTTP/2 failure (RFC 9113 §5.4.1).
     * @note The whole session is done once one of these fires, not just one stream.
     * @param code the HTTP/2 error code for this failure.
     * @param msg human-readable description.
     * @param last_stream_id highest stream id processed before bailing.
     */
    ConnectionError(
        Http2ErrorCode code,
        const std::string& msg,
        std::uint32_t last_stream_id = MAX_CONNECTED_STREAMS
    ) :
        Http2Exception{code, msg},
        m_last_stream_id{last_stream_id}
    {
    }

    /**
     * @brief Gets the last stream id processed before the connection went down.
     * @return the last processed stream id.
     */
    [[nodiscard]] std::uint32_t get_last_stream_id() const
    {
        return m_last_stream_id;
    }

private:
    std::uint32_t m_last_stream_id;
};


} // namespace io::error::http
