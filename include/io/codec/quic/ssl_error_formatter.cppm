module;

#include <openssl/err.h>

export module io_quic:ssl_error_formatter;

import std;

namespace quic::crypto {

/** @brief Renders the newest OpenSSL error from the thread-local queue. */
class SslErrorFormatter
{
public:
    [[nodiscard]] std::string operator()() const
    {
        char buf[256];
        ERR_error_string_n(
            ERR_get_error(),
            buf,
            sizeof(buf)
        );          // FIXME(clang-tidy): array-to-pointer decay
        return buf; // FIXME(clang-tidy): array-to-pointer decay
    }
};

} // namespace quic::crypto
