export module error:decode_error;

import std;

export namespace io::error::http {

// Base class for all HPACK decoding errors
class DecodeError : public std::runtime_error
{
public:
    /**
     * @brief Builds a bare `DecodeError` around an HPACK failure message.
     * @param msg the failure description.
     */
    explicit DecodeError(const std::string& msg) :
        std::runtime_error{msg}
    {
    }
};


} // namespace io::error::http
