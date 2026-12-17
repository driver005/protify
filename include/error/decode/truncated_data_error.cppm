export module error:truncated_data_error;

import std;
import :decode_error;

export namespace io::error::http {

// Unexpected end of header block
class TruncatedDataError : public DecodeError
{
public:
    /** @brief Builds an error for a header block that ends mid-decode. */
    TruncatedDataError() :
        DecodeError{"hpack: unexpected end of header block"}
    {
    }
};


} // namespace io::error::http
