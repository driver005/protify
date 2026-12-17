export module error:integer_decode_error;

import std;
import :decode_error;

export namespace io::error::http {

// Integer overflow or malformed continuation
class IntegerDecodeError : public DecodeError
{
public:
    /**
     * @brief Builds an error for HPACK integer overflow or a malformed continuation.
     * @param msg the failure description.
     */
    explicit IntegerDecodeError(const std::string& msg) :
        DecodeError{std::format("hpack: integer decode error — {}", msg)}
    {
    }
};


} // namespace io::error::http
