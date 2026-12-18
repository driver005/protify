/**
 * @brief Crypto module: libsodium-backed key management, key agreement, and Double Ratchet sessions.
 *
 * The module is split into four layers:
 *
 * 1. Runtime (`runtime/`)
 *    - `SecureBytes` owns fixed-size secret buffers and zeroizes them on move and destruction.
 *    - `SodiumRuntime` is an injected service around libsodium primitives (randomness, HMAC-SHA256,
 *      HKDF-SHA256, X25519, Ed25519, XChaCha20-Poly1305, constant-time compare, zeroization).
 *      Construct one runtime and pass it explicitly; no global crypto state is used.
 *
 * 2. Keys (`key/`)
 *    - Value types: `PublicKey`, `Signature`, `SecretKey`, `X25519KeyPair`, `IdentityKeyPair`.
 *    - Records: `SignedPreKey`, `OneTimePreKey`, and their public wire counterparts.
 *    - `KeyStore` tracks identity keys, current/previous signed prekeys, and available one-time
 *      prekeys. One-time prekeys are consumed exactly once; ids are monotonic and checked for
 *      overflow.
 *    - `KeyExchange` runs an X3DH-style handshake using the local `KeyStore` and a remote
 *      `PreKeyBundle`, producing a shared secret plus an initiation message for the responder.
 *
 * 3. Ratchet (`ratchet/`)
 *    - `ChainKey` keeps a precomputed next `(message_key, next_chain_key)` pair. `advance()` consumes
 *      the cached message key, moves to the cached next chain key, and immediately precomputes the
 *      following pair.
 *    - `SkippedKeyStore` stores bounded out-of-order message keys keyed by
 *      `(ratchet_public_key, message_number)`.
 *    - `DoubleRatchet` combines root-key DH ratchets, sending/receiving chains, AEAD encryption,
 *      replay detection, skipped-key limits, and transactional decrypt state updates.
 *
 * 4. Sessions (`session/`)
 *    - `CryptoSession` wraps a `DoubleRatchet` with a `SessionId` and `PeerId`.
 *    - `SessionStore` owns sessions behind a mutex and keeps one active session per peer.
 *    - `CryptoService` orchestrates outbound/inbound session creation through `KeyExchange`,
 *      `KeyStore`, and `SessionStore`.
 *
 * Security invariants:
 * - Secrets are cleared when their owning wrapper is cleared or destroyed.
 * - Failed decrypts do not advance ratchet counters, chains, or consume skipped keys.
 * - If a message would skip more keys than configured, it is rejected, temporary keys are
 *   zeroized, and that session's skipped-key cache is cleared.
 * - AEAD authenticates the base associated data, the serialized ratchet header, and any
 *   per-message associated data.
 *
 * Key bytes and wire layout:
 * - 32-byte keys; 64-byte Ed25519 signatures; 24-byte XChaCha20-Poly1305 nonce; 16-byte AEAD tag.
 * - `RatchetHeader`: 32-byte ratchet key + 4-byte big-endian previous chain length + 4-byte
 *   big-endian message number.
 * - `RatchetMessage`: 40-byte header + 24-byte nonce + ciphertext with 16-byte tag.
 * - `KeyExchangeInitiation`: version byte `1`, 32-byte identity signing key, 32-byte ephemeral key,
 *   4-byte big-endian signed-prekey id, 1-byte optional-one-time-prekey flag, optional 4-byte
 *   big-endian one-time-prekey id.
 */
export module crypto;

export import :secure_bytes;
export import :sodium_runtime;
export import :secret_key;
export import :public_key;
export import :signature;
export import :x25519_key_pair;
export import :identity_key_pair;
export import :signed_pre_key;
export import :signed_pre_key_public;
export import :one_time_pre_key;
export import :one_time_pre_key_public;
export import :pre_key_bundle;
export import :key_exchange_initiation;
export import :key_exchange_result;
export import :key_exchange_initiator_output;
export import :key_store_options;
export import :key_store;
export import :key_exchange;
export import :ratchet_config;
export import :nonce;
export import :ratchet_header;
export import :ratchet_message;
export import :skipped_key_id;
export import :chain_key;
export import :skipped_key_store;
export import :double_ratchet;
export import :session_id;
export import :peer_id;
export import :crypto_session;
export import :outbound_session;
export import :session_store;
export import :crypto_service;
