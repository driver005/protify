export module error:http2_exception;

import std;
import :http2_error_code;

export namespace io::error::http {

// Base class for HTTP/2 protocol errors
class Http2Exception : public std::runtime_error
{
public:
    /**
     * @brief Builds an `Http2Exception` with an RFC 9113 error code and a message.
     * @param code the HTTP/2 error code (RFC 9113 §7).
     * @param msg human-readable description, forwarded to `std::runtime_error`.
     */
    Http2Exception(Http2ErrorCode code, const std::string& msg) :
        std::runtime_error(msg),
        m_error_code(code)
    {
    }

    /**
     * @brief Gets the RFC 9113 error code this exception carries.
     * @return the HTTP/2 error code.
     */
    [[nodiscard]] Http2ErrorCode get_code() const
    {
        return m_error_code;
    }

private:
    Http2ErrorCode m_error_code;
};


} // namespace io::error::http
