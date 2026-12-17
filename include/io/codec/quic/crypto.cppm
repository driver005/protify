module;
#include <cassert>
#include <openssl/err.h>
#include <openssl/rand.h>
export module io_quic:crypto;

import std;
import :types;
// quic:crypto is now minimal — OpenSSL 3.6 QUIC handles all key derivation,
// HKDF, AEAD, and header protection internally via OSSL_QUIC_server_method().
// Only random byte generation and CID construction remain here.

export import :crypto_error;
namespace quic::crypto {

export class Crypto
{
public:
    void random_bytes(std::span<std::byte> out) const;
    template<std::size_t Len = CID_DEFAULT_LEN>
    [[nodiscard]] ConnectionId generate_cid() const;
    [[nodiscard]] ConnectionId generate_cid(std::size_t len) const;
};

void Crypto::random_bytes(std::span<std::byte> out) const
{
    // RAND_bytes returns 1 on success — anything else means the CSPRNG came up short, no cap,
    // straight throw instead of handing back weak/partial randomness.
    // std::byte and unsigned char are both 1-byte character types; casting through void* is
    // well-defined (C++ [expr.static.cast]/13) and avoids reinterpret_cast at the call site.
    if (RAND_bytes(
            static_cast<unsigned char*>(static_cast<void*>(out.data())),
            static_cast<int>(out.size())
        ) != 1) {
        throw CryptoError("RAND_bytes");
    }
}

template<std::size_t Len>
ConnectionId Crypto::generate_cid() const
{
    static_assert(Len <= CID_MAX_LEN);
    // Stamp the length up front, then fill the CID's own storage with fresh random bytes.
    ConnectionId cid;
    cid.len = static_cast<std::uint8_t>(Len);
    random_bytes(std::as_writable_bytes(std::span{cid.data, Len}));
    return cid;
}

ConnectionId Crypto::generate_cid(std::size_t len) const
{
    assert(len <= CID_MAX_LEN);
    // Runtime-length sibling of the template above — same motion, just `len` isn't known
    // at compile time here.
    ConnectionId cid;
    cid.len = static_cast<std::uint8_t>(len);
    random_bytes(std::as_writable_bytes(std::span{cid.data, len}));
    return cid;
}

} // namespace quic::crypto

// TlsContext/TlsSession/Connection all need real cert files or a live SSL* from an accepted
// QUIC connection to do anything meaningful — not reproducible here. random_bytes()/
// generate_cid() are pure CSPRNG calls with no live network/handshake involved, so they're
// tested directly. CryptoError needs a genuinely-queued OpenSSL error to construct
// meaningfully; skipped as low-value to fake.
