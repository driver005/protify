export module error:huffman_decode_error;

import std;
import :decode_error;

export namespace io::error::http {

// Huffman decoding failure
class HuffmanDecodeError : public DecodeError
{
public:
    /**
     * @brief Builds an error wrapping a Huffman decode failure.
     * @param msg the failure description.
     */
    explicit HuffmanDecodeError(const std::string& msg) :
        DecodeError{std::format("hpack: huffman error — {}", msg)}
    {
    }
};


} // namespace io::error::http
