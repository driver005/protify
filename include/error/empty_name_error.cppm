export module error:empty_name_error;

import std;
import :decode_error;

export namespace io::error::http {

// Empty header name in a literal representation
class EmptyNameError : public DecodeError
{
public:
    /** @brief Builds an error for a literal header field with an empty name. */
    EmptyNameError() :
        DecodeError{"hpack: literal header field has empty name"}
    {
    }
};


} // namespace io::error::http
