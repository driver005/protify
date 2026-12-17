module;
#include <openssl/err.h>
export module io_quic:crypto_error;

import std;
import :ssl_error_formatter;

namespace quic::crypto {

export class CryptoError : public std::runtime_error
{
public:
    /**
     * @brief Builds the message from `ctx` plus the top OpenSSL error; call it right after.
     * @param ctx short label for the failed operation (e.g. "RAND_bytes").
     */
    explicit CryptoError(std::string_view ctx) :
        std::runtime_error(std::string(ctx) + ": " + SslErrorFormatter{}())
    {
    }

};

} // namespace quic::crypto
