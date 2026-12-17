export module error:compression_error;

import std;

export namespace io::error::http {

class CompressionError : public std::runtime_error
{
public:
    /**
     * @brief Builds a bare `CompressionError` around an HPACK compression failure.
     * @param msg the failure description.
     */
    explicit CompressionError(const std::string& msg) :
        std::runtime_error{msg}
    {
    }
};


} // namespace io::error::http
