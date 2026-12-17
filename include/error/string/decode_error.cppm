export module error:string_decode_error;

import std;
import :decode_error;

export namespace io::error::http {

class StringDecodeError : public DecodeError
{
public:
    /**
     * @brief Builds an error wrapping a string-literal decode failure.
     * @param msg the failure description.
     */
    explicit StringDecodeError(const std::string& msg) :
        DecodeError{std::format("hpack: string decode error — {}", msg)}
    {
    }
};


} // namespace io::error::http
