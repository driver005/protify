module;

#include <openssl/err.h>

export module error:tls_error;

import std;

export namespace io::error::http {

class TlsError : std::runtime_error
{
public:
    /**
     * @brief Builds a TLS error from the pending OpenSSL error on this thread.
     * @param ctx short context string prefixed onto the OpenSSL error text.
     */
    explicit TlsError(std::string_view ctx) :
        std::runtime_error{
            [ctx]()
            {
                char buf[256];
                ::ERR_error_string_n(
                    ::ERR_get_error(),
                    buf,
                    sizeof(buf)
                );                                    // FIXME(clang-tidy): array-to-pointer decay
                return std::string(ctx) + ": " + buf; // FIXME(clang-tidy): array-to-pointer decay
            }()
        }
    {
    }

private:
};


} // namespace io::error::http
