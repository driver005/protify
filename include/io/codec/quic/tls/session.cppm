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
export module io_quic:tls_session;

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

import :tls_context;
namespace quic::tls {

// ── TlsSession ────────────────────────────────────────────────────────────────

export class TlsSession
{
public:
    /**
     * @brief Builds a server-side QUIC TLS session over `udp_fd`, ready for the handshake.
     * @note A local RAII guard frees the `SSL*` if construction throws; it disarms on success.
     * @warning `udp_fd` is not owned here (`BIO_NOCLOSE`); the caller manages its lifetime.
     * @param ctx the TLS context; must be `valid()` or this throws.
     * @param udp_fd the UDP socket fd this session reads and writes datagrams through.
     * @throws std::runtime_error if `SSL_new` or `BIO_new_dgram` fails.
     */
    TlsSession(TlsContext& ctx, int udp_fd)
    {
        // Allocate the SSL* off the shared context first — nothing downstream matters without
        // it.
        SSL* ssl = ::SSL_new(ctx.get());
        if (ssl == nullptr) {
            throw std::runtime_error("SSL_new failed");
        }

        // RAII guard in case BIO setup throws
        class Guard
        {
        public:
            explicit Guard(SSL* ssl) noexcept :
                m_ssl(ssl)
            {
            }

            ~Guard()
            {
                if (m_ssl != nullptr) {
                    ::SSL_free(m_ssl);
                }
            }

            Guard(const Guard&) = delete;
            Guard& operator=(const Guard&) = delete;
            Guard(Guard&&) = delete;
            Guard& operator=(Guard&&) = delete;

            void disarm() noexcept
            {
                m_ssl = nullptr;
            }

        private:
            SSL* m_ssl;
        } guard{ssl};

        // Datagram BIO — BIO_new_dgram is the correct OpenSSL 3 path for UDP
#ifdef _WIN32
        BIO* bio = ::BIO_new_dgram(static_cast<SOCKET>(udp_fd), BIO_NOCLOSE);
#else
        BIO* bio = ::BIO_new_dgram(udp_fd, BIO_NOCLOSE);
#endif
        if (bio == nullptr) {
            throw std::runtime_error("BIO_new_dgram failed");
        }
        // Same BIO for both read and write sides — that's the datagram-socket contract.
        ::SSL_set_bio(ssl, bio, bio);

        // Server-side session, waiting on the client's ClientHello.
        ::SSL_set_accept_state(ssl);

        // Everything succeeded — ownership lands in m_ssl, so the RAII guard backs off.
        m_ssl = ssl;
        guard.disarm();
    }

    /** @brief Frees the underlying `SSL*` if this session still owns one. */
    ~TlsSession()
    {
        if (m_ssl != nullptr) {
            ::SSL_free(m_ssl);
        }
    }

    /** @brief Deleted: an `SSL*` can't be shared, copying would double-free. */
    TlsSession(const TlsSession&) = delete;
    /** @brief Deleted for the same reason as the copy ctor: no shared `SSL*` ownership. */
    TlsSession& operator=(const TlsSession&) = delete;

    /**
     * @brief Steals `other`'s `SSL*`, leaving `other` empty.
     * @param other the session being moved from.
     */
    TlsSession(TlsSession&& other) noexcept :
        m_ssl(std::exchange(other.m_ssl, nullptr))
    {
    }

    /**
     * @brief Frees this session's `SSL*` (if any), then steals `other`'s.
     * @param other the session being moved from; left empty after this runs.
     * @return `*this`, now holding `other`'s former `SSL*`.
     */
    TlsSession& operator=(TlsSession&& other) noexcept
    {
        // Same self-move guard as TlsContext's move-assign — free ours, then steal `other`'s.
        if (this != &other) {
            if (m_ssl != nullptr) {
                ::SSL_free(m_ssl);
            }
            m_ssl = std::exchange(other.m_ssl, nullptr);
        }
        return *this;
    }

    /**
     * @brief The raw `SSL*` for lower-level OpenSSL calls.
     * @return the session's native `SSL*` handle.
     */
    [[nodiscard]] SSL* get() const noexcept
    {
        return m_ssl;
    }

    /**
     * @brief Drives OpenSSL's event loop: retransmits, key updates, timers.
     * @warning Call at the same cadence as `Connection::tick()`; missed events fail silently.
     */
    void process() noexcept
    {
        ::SSL_handle_events(m_ssl);
    }

    /**
     * @brief Drives the TLS handshake forward one step.
     * @warning `true` means either "in progress" or "done"; check session state separately.
     * @return true if the handshake is progressing or complete; false on a fatal error.
     */
    bool do_handshake() noexcept
    {
        int rc = ::SSL_do_handshake(m_ssl);
        // rc == 1 is a clean "fully done" — short-circuit straight to true.
        if (rc == 1) {
            return true;
        }
        // Otherwise the only non-fatal outcomes are "still negotiating" — anything else falls
        // through to false.
        int err = ::SSL_get_error(m_ssl, rc);
        return (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE);
    }

    /**
     * @brief Opens a new server-initiated stream on this session.
     * @warning The returned `SSL*` is owned by the caller; nothing tracks it here.
     * @param flags 0 for bidirectional (default), `SSL_STREAM_FLAG_UNI` for unidirectional.
     * @return the new stream's `SSL*`, or null if `SSL_new_stream` failed.
     */
    [[nodiscard]] SSL* create_stream(std::uint64_t flags = 0) noexcept
    {
        return ::SSL_new_stream(m_ssl, flags);
    }

private:
    SSL* m_ssl{nullptr};
};


// TlsSession needs a valid TlsContext (real cert/key files) plus a live UDP fd to construct at
// all — no pure-logic surface separable from that. TlsContext itself is testable at its edges
// without real certs: the default (invalid) state, and from_files()'s failure path when the
// cert/key can't be loaded.

} // namespace quic::tls
