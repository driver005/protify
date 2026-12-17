module;

#include <cstdio>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/ssl.h>

export module io_base_engine:sonic_ssl_initializer;

import std;

export class SSLAutoInitializer
{
public:
    /**
     * @brief Initializes OpenSSL once, before `main()` runs.
     * @throws std::runtime_error if either init call fails.
     * @warning A throw here happens during static init; there is no recovery path.
     */
    // noexcept: every throwing path below is caught internally and turned into an explicit,
    // logged std::terminate() (see the try/catch), so this constructor genuinely cannot let an
    // exception escape — which is what let AUTO_INIT below drop its
    // bugprone-throwing-static-initialization finding without any behavior change.
    SSLAutoInitializer() noexcept
    {
        // Everything below used to let a std::runtime_error escape straight out of static
        // initialization (before main() even runs), which is what
        // bugprone-throwing-static-initialization flags — an exception there can't be caught by
        // anything, it just hits the default terminate handler. Wrapped in try/catch so the
        // failure path is an explicit, logged std::terminate() instead of an implicit one; the
        // "program's toast either way" outcome documented above is unchanged.
        try {
            // Load the SSL string tables first, then the crypto side (ciphers, digests, config) —
            // both need to succeed before anything downstream can touch OpenSSL safely.
            int ssl_init = OPENSSL_init_ssl(
                OPENSSL_INIT_LOAD_SSL_STRINGS | OPENSSL_INIT_LOAD_CRYPTO_STRINGS,
                nullptr
            );

            int crypto_init = OPENSSL_init_crypto(
                OPENSSL_INIT_LOAD_CONFIG | OPENSSL_INIT_ADD_ALL_CIPHERS |
                    OPENSSL_INIT_ADD_ALL_DIGESTS,
                nullptr
            );

            // Either init call returning 0 means OpenSSL never came up — nothing to do but bail.
            if (ssl_init == 0 || crypto_init == 0) {
                throw std::runtime_error(
                    "Failed to initialize OpenSSL libraries (Fatal - plesae check "
                    "online or create a new issue)"
                );
                ERR_print_errors_fp(stderr);
            }
            std::println("OpenSSL libraries initialized successfully (DevInfo)");
        } catch (const std::exception& caught_error) {
            // The diagnostic print itself could in theory throw (format/allocation failure);
            // swallow that too so this constructor can never let anything past std::terminate()
            // below — this catch block already means the whole program is toast either way, per
            // the class-level @warning above.
            try {
                std::println(
                    stderr,
                    "Fatal: OpenSSL static initialization failed: {}",
                    caught_error.what()
                );
            } catch (...) { // NOLINT(bugprone-empty-catch) — best-effort diagnostic only,
                            // std::terminate() below fires unconditionally either way
                // Best-effort diagnostic only — terminate() below fires regardless.
            }
            std::terminate();
        }
    }
};

export inline const SSLAutoInitializer AUTO_INIT;
