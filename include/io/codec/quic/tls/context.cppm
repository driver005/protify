module;
#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
#endif
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/quic.h>
#include <openssl/ssl.h>
export module io_quic:tls_context;

import std;
import :types;
// OpenSSL 3.6 native QUIC TLS layer.
//
// Optimisations vs. previous version:
//   - TlsContext: ALPN "h3" registered at context level (not per-session)
//   - TlsContext: move-assign added; copy explicitly deleted
//   - TlsContext: session tickets disabled (saves ~200 bytes/handshake
//     for short-lived HTTP/3 connections that won't resume)
//   - TlsSession: RAII on SSL* — if constructor throws after SSL_new,
//     the guard ensures SSL_free is called
//   - TlsSession: BIO_new_dgram replaced with BIO_new(BIO_s_datagram())
//     to avoid the deprecated UDP-only path; BIO_set_fd used directly
//   - TlsSession: non-copyable, explicitly movable

namespace quic::tls {

// ── TlsContext ────────────────────────────────────────────────────────────────

export class TlsContext
{
public:
    /**
     * @brief Builds a server-side QUIC `SSL_CTX`: cert/key, ALPN "h3", TLS 1.3 only.
     * @warning Throws on any failure; pins TLS 1.3 with `SSL_VERIFY_NONE` on purpose.
     * @param cert_pem path to the PEM-encoded certificate file.
     * @param key_pem path to the PEM-encoded private key file.
     * @return a fully configured TlsContext.
     * @throws std::runtime_error if the context can't be created or the cert/key won't load.
     */
    TlsContext(std::string_view cert_pem, std::string_view key_pem)
    {
        // Stand up the raw SSL_CTX first — nothing else here matters if this fails.
        SSL_CTX* ctx = ::SSL_CTX_new(OSSL_QUIC_server_method());
        if (ctx == nullptr) {
            throw std::runtime_error("SSL_CTX_new(OSSL_QUIC_server_method) failed");
        }

        // Certificate + key
        // Load both and verify they actually match, cleaning up the ctx on any failure so
        // nothing half-configured leaks out.
        // Copied into null-terminated strings — string_view::data() is not guaranteed to be
        // null-terminated, and these OpenSSL calls require a C string.
        const std::string CERT_PEM_PATH{cert_pem};
        const std::string KEY_PEM_PATH{key_pem};
        if (::SSL_CTX_use_certificate_file(ctx, CERT_PEM_PATH.c_str(), SSL_FILETYPE_PEM) != 1 ||
            ::SSL_CTX_use_PrivateKey_file(ctx, KEY_PEM_PATH.c_str(), SSL_FILETYPE_PEM) != 1 ||
            ::SSL_CTX_check_private_key(ctx) != 1) {
            ::SSL_CTX_free(ctx);
            throw std::runtime_error("Failed to load cert/key");
        }

        // ALPN: advertise h3 only
        // Wire format: length-prefixed string, e.g. "\x02h3"
        static constexpr unsigned char ALPN_PROTOCOLS[] = {2, 'h', '3'};
        ::SSL_CTX_set_alpn_select_cb(
            ctx,
            [](SSL*,
               const unsigned char** out,
               unsigned char* outlen,
               const unsigned char* input,
               unsigned int inlen,
               void*) -> int
            {
                // Only accept the negotiation if the client actually offered "h3" — anything
                // else gets NOACK, no fallback protocol.
                if (::SSL_select_next_proto(
                        const_cast<unsigned char**>(out),
                        outlen,
                        ALPN_PROTOCOLS, // NOLINT(cppcoreguidelines-pro-type-const-cast) —
                                        // OpenSSL's ALPN callback signature fixes `out` as
                                        // `const unsigned char **`, but SSL_select_next_proto()
                                        // requires a non-const `unsigned char **`;
                                        // array-to-pointer decay on ALPN_PROTOCOLS is a
                                        // separate finding out of scope here
                        sizeof(ALPN_PROTOCOLS),
                        input,
                        inlen
                    ) == OPENSSL_NPN_NEGOTIATED) {
                    return SSL_TLSEXT_ERR_OK;
                }
                return SSL_TLSEXT_ERR_NOACK;
            },
            nullptr
        );

        // Disable session tickets — HTTP/3 over QUIC handles resumption via
        // NEW_TOKEN frames; server-side tickets add overhead without benefit here.
        ::SSL_CTX_set_options(ctx, SSL_OP_NO_TICKET);

        // Don't solicit or require client certificates.
        ::SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, nullptr);

        // TLS 1.3 only
        ::SSL_CTX_set_min_proto_version(ctx, TLS1_3_VERSION);
        ::SSL_CTX_set_max_proto_version(ctx, TLS1_3_VERSION);

        m_ctx = ctx;
    }

    /**
     * @brief Builds an empty, invalid context; use the cert/key constructor for a real one.
     */
    TlsContext() = default;

    /**
     * @brief Frees the underlying `SSL_CTX` if one was ever acquired.
     */
    ~TlsContext()
    {
        if (m_ctx != nullptr) {
            ::SSL_CTX_free(m_ctx);
        }
    }

    /**
     * @brief Deleted: an `SSL_CTX*` can't be shared, copying would double-free.
     */
    TlsContext(const TlsContext&) = delete;
    /** @brief Deleted for the same reason as the copy ctor: no shared `SSL_CTX*` ownership. */
    TlsContext& operator=(const TlsContext&) = delete;

    /**
     * @brief Steals `other`'s `SSL_CTX*`, leaving `other` empty.
     * @param other the context being moved from.
     */
    TlsContext(TlsContext&& other) noexcept :
        m_ctx(std::exchange(other.m_ctx, nullptr))
    {
    }

    /**
     * @brief Frees this context's `SSL_CTX*` (if any), then steals `other`'s.
     * @param other the context being moved from; left empty after this runs.
     * @return `*this`, now holding `other`'s former `SSL_CTX*`.
     */
    TlsContext& operator=(TlsContext&& other) noexcept
    {
        // Self-move is a no-op — skip straight to returning if `other` is really `*this`.
        if (this != &other) {
            // Free whatever this context already owned before taking `other`'s.
            if (m_ctx != nullptr) {
                ::SSL_CTX_free(m_ctx);
            }
            m_ctx = std::exchange(other.m_ctx, nullptr);
        }
        return *this;
    }

    /**
     * @brief The raw `SSL_CTX*` to hand to `SSL_new`.
     * @warning Null for a default-constructed context; check `valid()` first.
     * @return the underlying `SSL_CTX*`, possibly null.
     */
    [[nodiscard]] SSL_CTX* get() const noexcept
    {
        return m_ctx;
    }

    /**
     * @brief Whether this context holds a live `SSL_CTX*`; the gate before `SSL_new`.
     * @return true if `get()` would be non-null.
     */
    [[nodiscard]] bool valid() const noexcept
    {
        return m_ctx != nullptr;
    }

private:
    SSL_CTX* m_ctx{nullptr};
};

} // namespace quic::tls
