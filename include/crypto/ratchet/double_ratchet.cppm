/**
 * @brief Double Ratchet session state machine for forward-secret, out-of-order messaging.
 *
 * State overview:
 * - `m_root_key`: 32-byte root key advanced on each DH ratchet step.
 * - `m_send_chain` / `m_recv_chain`: optional HMAC-SHA256 chain keys with precomputed lookahead.
 * - `m_send_ratchet_key`: current local X25519 ratchet key pair.
 * - `m_recv_ratchet_key`: latest remote X25519 ratchet public key, if a receiving chain exists.
 * - `m_send_count` / `m_recv_count` / `m_previous_send_count`: `Ns`, `Nr`, and `PN` header counters.
 * - `m_skipped_keys`: bounded skipped message-key store keyed by `(ratchet_key, number)`.
 * - `m_associated_data`: base AD established during key exchange (identity public keys).
 *
 * Initialization:
 * - Initiator uses the shared secret as root key, generates a fresh local DH ratchet key pair,
 *   treats the responder's signed prekey public key as the initial remote ratchet key, and derives
 *   the initial sending chain and new root key (no receiving chain yet).
 * - Responder starts with the shared secret as root key, keeps the signed-prekey key pair as its
 *   initial local ratchet key pair, and has no sending/receiving chains until the first inbound
 *   header triggers a DH ratchet step.
 *
 * Key derivation:
 * - Root/chain split: HKDF-SHA256(salt = current root key, ikm = X25519 DH output,
 *   info = `protify-double-ratchet-rk-v1`) -> 32-byte new root key + 32-byte chain key.
 * - Chain step: `ChainKey` uses HMAC-SHA256 tags `0x01` (message key) and `0x02` (next chain key).
 *
 * Encryption:
 * - Uses the current sending header (`ratchet_key`, `PN`, `N`), a fresh random 24-byte nonce,
 *   and XChaCha20-Poly1305 with associated data:
 *   `base_associated_data || header_bytes || caller_associated_data`.
 * - Precomputes the next chain key pair before returning; message keys are cleared after use.
 *
 * Decryption:
 * 1. Copies state into a staged clone; live state changes only after AEAD authentication succeeds.
 * 2. Looks up an existing skipped key by `(header.ratchet_key, header.number)` first.
 * 3. If header matches the current receiving ratchet key, rejects numbers below `Nr` as replays
 *    and derives skipped keys up to the target number.
 * 4. Otherwise skips old receiving-chain keys up to `header.previous_chain_length()`, performs a
 *    DH ratchet step (new receiving chain, fresh local ratchet key, new sending chain), then
 *    derives/skips within the new receiving chain to `header.number`.
 * 5. AEAD failure discards the staged clone so counters, chains, and skipped keys remain unchanged.
 *
 * Overflow policy:
 * - Gaps larger than `max_skip` or stored keys beyond `max_stored_skipped_keys` throw
 *   `TooManySkippedKeys` before deriving the gap.
 * - On that error the session's live skipped-key cache is cleared (zeroized), while ratchet keys,
 *   chains, and counters remain at their previous state.
 *
 * Thread safety: a single `DoubleRatchet` instance is not internally synchronized. `SessionStore`
 * serializes operations per session with a mutex.
 */
export module crypto:double_ratchet;

import std;
import error;
import :chain_key;
import :nonce;
import :public_key;
import :ratchet_config;
import :ratchet_header;
import :ratchet_message;
import :secret_key;
import :secure_bytes;
import :skipped_key_id;
import :skipped_key_store;
import :sodium_runtime;
import :x25519_key_pair;

export namespace crypto {

/** @brief Move-only Double Ratchet session state with transactional decrypt. */
class DoubleRatchet
{
public:
    /**
     * @brief Initializes the initiator side after key exchange.
     *
     * Generates a fresh local X25519 ratchet key pair and derives the first root/sending chain
     * from the shared secret and DH with the responder's signed prekey public key.
     *
     * @param runtime injected crypto runtime.
     * @param config validated session limits.
     * @param shared_secret agreement secret; consumed as initial root key input.
     * @param remote_signed_prekey responder signed-prekey public key (initial remote ratchet key).
     * @param associated_data base associated data from identity public keys.
     * @return Initialized initiator ratchet with a sending chain and no receiving chain.
     * @throws CryptoError on config/key/DH failure.
     */
    [[nodiscard]] static DoubleRatchet initiator(
        SodiumRuntime& runtime,
        RatchetConfig config,
        SecretKey shared_secret,
        const PublicKey& remote_signed_prekey,
        std::span<const std::byte> associated_data
    )
    {
        config.validate();
        X25519KeyPair send_ratchet{runtime};
        auto [root_key, chain_key] = derive_root_and_chain(
            runtime,
            shared_secret,
            send_ratchet.secret_key().span(),
            remote_signed_prekey.span()
        );
        std::optional<ChainKey> send_chain;
        send_chain.emplace(runtime, std::move(chain_key));
        std::optional<PublicKey> recv_ratchet{remote_signed_prekey};
        SkippedKeyStore skipped{runtime, config.max_stored_skipped_keys};
        std::vector<std::byte> ad(associated_data.begin(), associated_data.end());
        return DoubleRatchet{
            runtime,
            std::move(config),
            std::move(root_key),
            std::move(send_chain),
            std::nullopt,
            std::move(send_ratchet),
            std::move(recv_ratchet),
            std::move(skipped),
            std::move(ad)
        };
    }

    /**
     * @brief Initializes the responder side after key exchange.
     *
     * The local signed-prekey key pair becomes the initial local ratchet key pair; no chains exist
     * until the first incoming message header triggers the first DH ratchet step.
     *
     * @param runtime injected crypto runtime.
     * @param config validated session limits.
     * @param shared_secret agreement secret used as initial root key.
     * @param local_signed_prekey signed-prekey key pair matching the published bundle.
     * @param associated_data base associated data from identity public keys.
     * @return Initialized responder ratchet waiting for the first message.
     */
    [[nodiscard]] static DoubleRatchet responder(
        SodiumRuntime& runtime,
        RatchetConfig config,
        SecretKey shared_secret,
        X25519KeyPair local_signed_prekey,
        std::span<const std::byte> associated_data
    )
    {
        config.validate();
        SkippedKeyStore skipped{runtime, config.max_stored_skipped_keys};
        std::vector<std::byte> ad(associated_data.begin(), associated_data.end());
        return DoubleRatchet{
            runtime,
            std::move(config),
            std::move(shared_secret),
            std::nullopt,
            std::nullopt,
            std::move(local_signed_prekey),
            std::nullopt,
            std::move(skipped),
            std::move(ad)
        };
    }

    DoubleRatchet(const DoubleRatchet&) = delete;
    DoubleRatchet& operator=(const DoubleRatchet&) = delete;
    DoubleRatchet(DoubleRatchet&&) noexcept = default;
    DoubleRatchet& operator=(DoubleRatchet&&) noexcept = default;
    ~DoubleRatchet() = default;

    /**
     * @brief Encrypts one plaintext message and advances the sending chain.
     *
     * Operates on a staged clone first; the live state is committed only after AEAD encryption
     * succeeds. Header carries current ratchet public key, `PN`, and `N`. Nonce is freshly random.
     * Caller associated data is concatenated after base AD and serialized header for AEAD.
     *
     * @param plaintext bytes to encrypt; may be empty.
     * @param associated_data optional per-message authenticated data.
     * @return Serialized-ready message with header, nonce, ciphertext, and tag.
     * @throws CryptoError with `InvalidMessage` if no sending chain exists, `CounterOverflow` if
     *         `N` is exhausted, `MessageTooLarge` if size limit exceeded.
     */
    [[nodiscard]] RatchetMessage encrypt(
        std::span<const std::byte> plaintext,
        std::span<const std::byte> associated_data = {}
    )
    {
        // Encrypt on a staged clone so any pre-commit failure leaves live state unchanged.
        DoubleRatchet staged = clone_staged();
        if (!staged.m_send_chain) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidMessage,
                "sending chain is not initialized"
            };
        }
        if (staged.m_send_count == std::numeric_limits<std::uint32_t>::max()) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::CounterOverflow,
                "sending message counter overflow"
            };
        }
        if (plaintext.size() > staged.m_config.max_message_size - 80U) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::MessageTooLarge,
                "plaintext exceeds configured message size limit"
            };
        }

        // Header carries current DH ratchet key, previous send count (PN), and message number N.
        RatchetHeader header{
            staged.m_send_ratchet_key.public_key(),
            staged.m_previous_send_count,
            staged.m_send_count
        };
        // Fresh random nonce per message; message keys are single-use via chain advance.
        std::array<std::byte, 24> nonce_bytes{};
        staged.m_runtime.get().random_bytes(nonce_bytes);
        Nonce nonce{nonce_bytes};
        SecretKey message_key = staged.m_send_chain->advance();
        ++staged.m_send_count;

        std::vector<std::byte> ciphertext(plaintext.size() + 16);
        const auto header_bytes = header.to_bytes();
        const auto auth_data = build_associated_data(
            staged.m_associated_data,
            header_bytes,
            associated_data
        );
        staged.m_runtime.get().aead_encrypt(
            message_key.span(),
            nonce.span(),
            auth_data,
            plaintext,
            ciphertext
        );

        RatchetMessage message{
            std::move(header),
            std::move(nonce),
            std::move(ciphertext)
        };
        *this = std::move(staged);
        return message;
    }

    /**
     * @brief Decrypts one message transactionally and updates receiving state on success.
     *
     * See the module comment for exact skipped-key/DH-ratchet lookup order. If skipped-key limits
     * are exceeded, the live skipped-key cache is cleared and `TooManySkippedKeys` is thrown while
     * ratchet keys/counters stay unchanged. AEAD or parsing failures leave live state untouched.
     *
     * @param message parsed ratchet message.
     * @param associated_data optional per-message authenticated data matching encryption.
     * @return Decrypted plaintext bytes.
     * @throws CryptoError with `MessageTooLarge`, `ReplayDetected`, `TooManySkippedKeys`,
     *         `CounterOverflow`, `InvalidMessage`, or `DecryptionFailed` as appropriate.
     */
    [[nodiscard]] std::vector<std::byte> decrypt(
        const RatchetMessage& message,
        std::span<const std::byte> associated_data = {}
    )
    {
        DoubleRatchet staged = clone_staged();
        // Decrypt on a clone; skipped keys, chains, and counters commit only after AEAD succeeds.
        const auto& header = message.header();
        if (message.ciphertext().size()
            > staged.m_config.max_message_size - 64U) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::MessageTooLarge,
                "ratchet message exceeds configured size limit"
            };
        }

        SecretKey message_key = [&]() -> SecretKey
        {
            try {
                return staged.derive_message_key(header);
            } catch (const io::error::crypto::CryptoError& error) {
                // Policy: on skipped-key overflow, clear the live skipped cache but keep
                // ratchet keys/counters untouched; the staged state is discarded.
                if (error.code()
                    == io::error::crypto::ErrorCode::TooManySkippedKeys) {
                    m_skipped_keys.clear();
                }
                throw;
            }
        }();

        const auto header_bytes = header.to_bytes();
        const auto auth_data = build_associated_data(
            staged.m_associated_data,
            header_bytes,
            associated_data
        );
        std::vector<std::byte> plaintext(message.ciphertext().size() - 16);
        const bool ok = staged.m_runtime.get().aead_decrypt(
            message_key.span(),
            message.nonce().span(),
            auth_data,
            message.ciphertext(),
            plaintext
        );
        if (!ok) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::DecryptionFailed,
                "ratchet message authentication failed"
            };
        }
        *this = std::move(staged);
        return plaintext;
    }

    /** @brief Current sending-chain message count (`Ns`). */
    [[nodiscard]] std::uint32_t sending_chain_length() const noexcept
    {
        return m_send_count;
    }

    /** @brief Current receiving-chain message count (`Nr`). */
    [[nodiscard]] std::uint32_t receiving_chain_length() const noexcept
    {
        return m_recv_count;
    }

    /** @brief Number of skipped message keys currently cached. */
    [[nodiscard]] std::size_t skipped_key_count() const noexcept
    {
        return m_skipped_keys.size();
    }

    /**
     * @brief Zeroizes root key, chains, ratchet keys, skipped keys, and resets counters/base AD.
     */
    void clear() noexcept
    {
        m_send_chain.reset();
        m_recv_chain.reset();
        m_root_key.clear();
        m_send_ratchet_key.clear();
        m_recv_ratchet_key.reset();
        m_skipped_keys.clear();
        m_associated_data.clear();
        m_send_count = 0;
        m_recv_count = 0;
        m_previous_send_count = 0;
    }

private:
    /**
     * @brief Internal state constructor populated by initiator/responder factories and clone_staged.
     */
    DoubleRatchet(
        SodiumRuntime& runtime,
        RatchetConfig config,
        SecretKey root_key,
        std::optional<ChainKey> send_chain,
        std::optional<ChainKey> recv_chain,
        X25519KeyPair send_ratchet_key,
        std::optional<PublicKey> recv_ratchet_key,
        SkippedKeyStore skipped_keys,
        std::vector<std::byte> associated_data
    ) :
        m_runtime{runtime},
        m_config{std::move(config)},
        m_root_key{std::move(root_key)},
        m_send_chain{std::move(send_chain)},
        m_recv_chain{std::move(recv_chain)},
        m_send_ratchet_key{std::move(send_ratchet_key)},
        m_recv_ratchet_key{std::move(recv_ratchet_key)},
        m_skipped_keys{std::move(skipped_keys)},
        m_associated_data{std::move(associated_data)}
    {
    }

    /**
     * @brief Derives new root key and chain key from root key + X25519 DH output.
     * @return Pair `(new_root_key, initial_chain_key)`.
     */
    [[nodiscard]] static std::pair<SecretKey, SecretKey> derive_root_and_chain(
        SodiumRuntime& runtime,
        const SecretKey& root_key,
        std::span<const std::byte> dh_secret,
        std::span<const std::byte> dh_public
    )
    {
        SecureBytes<32> dh{};
        runtime.x25519(dh_secret, dh_public, dh.span());
        constexpr std::string_view info_text = "protify-double-ratchet-rk-v1";
        const auto* info_bytes = reinterpret_cast<const std::byte*>(info_text.data());
        const std::span<const std::byte> info{info_bytes, info_text.size()};
        SecureBytes<64> output{};
        runtime.hkdf_sha256(root_key.span(), dh.span(), info, output.span());
        SecretKey new_root{output.span().subspan(0, 32)};
        SecretKey new_chain{output.span().subspan(32, 32)};
        return {std::move(new_root), std::move(new_chain)};
    }

    /**
     * @brief Builds AEAD associated data from base AD, header bytes, and caller AD.
     */
    [[nodiscard]] static std::vector<std::byte> build_associated_data(
        const std::vector<std::byte>& base,
        const std::array<std::byte, 40>& header_bytes,
        std::span<const std::byte> extra
    )
    {
        std::vector<std::byte> result;
        result.reserve(base.size() + header_bytes.size() + extra.size());
        result.insert(result.end(), base.begin(), base.end());
        result.insert(result.end(), header_bytes.begin(), header_bytes.end());
        result.insert(result.end(), extra.begin(), extra.end());
        return result;
    }

    /**
     * @brief Deep-clones secret state for transactional encrypt/decrypt rollback.
     */
    [[nodiscard]] DoubleRatchet clone_staged() const
    {
        std::optional<ChainKey> send_chain;
        if (m_send_chain) {
            send_chain.emplace(m_send_chain->clone());
        }
        std::optional<ChainKey> recv_chain;
        if (m_recv_chain) {
            recv_chain.emplace(m_recv_chain->clone());
        }
        DoubleRatchet copy{
            m_runtime.get(),
            m_config,
            m_root_key.clone(),
            std::move(send_chain),
            std::move(recv_chain),
            m_send_ratchet_key.clone(),
            m_recv_ratchet_key,
            m_skipped_keys.clone(),
            m_associated_data
        };
        copy.m_send_count = m_send_count;
        copy.m_recv_count = m_recv_count;
        copy.m_previous_send_count = m_previous_send_count;
        return copy;
    }

    /**
     * @brief Advances receiving chain to `until`, caching skipped message keys.
     *
     * Enforces both `max_skip` and `max_stored_skipped_keys` before deriving any key. Throws
     * `TooManySkippedKeys` when the gap or cache size would exceed limits.
     *
     * @param ratchet_key chain public key used in skipped-key ids.
     * @param until target counter to advance to (exclusive).
     */
    void skip_receiving_keys(const PublicKey& ratchet_key, std::uint32_t until)
    {
        if (!m_recv_chain || !m_recv_ratchet_key || until <= m_recv_count) {
            return;
        }
        const auto gap = static_cast<std::uint64_t>(until)
                       - static_cast<std::uint64_t>(m_recv_count);
        if (gap > m_config.max_skip
            || gap > m_config.max_stored_skipped_keys
            || m_skipped_keys.size() > m_config.max_stored_skipped_keys - gap) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::TooManySkippedKeys,
                "too many skipped messages"
            };
        }
        while (m_recv_count < until) {
            SecretKey skipped_key = m_recv_chain->advance();
            m_skipped_keys.insert(
                SkippedKeyId{ratchet_key, m_recv_count},
                std::move(skipped_key)
            );
            ++m_recv_count;
        }
    }

    /**
     * @brief Performs a DH ratchet step for a new remote ratchet public key.
     *
     * Updates `PN`, resets counters, derives new receiving chain with old local ratchet key,
     * generates a fresh local ratchet key pair, and derives new sending chain.
     */
    void perform_dh_ratchet(const PublicKey& remote_ratchet_key)
    {
        m_previous_send_count = m_send_count;
        m_send_count = 0;
        m_recv_count = 0;
        m_recv_ratchet_key = remote_ratchet_key;

        auto [root_after_recv, recv_chain_key] = derive_root_and_chain(
            m_runtime.get(),
            m_root_key,
            m_send_ratchet_key.secret_key().span(),
            remote_ratchet_key.span()
        );
        m_root_key = std::move(root_after_recv);
        m_recv_chain.reset();
        m_recv_chain.emplace(m_runtime.get(), std::move(recv_chain_key));

        m_send_ratchet_key = X25519KeyPair{m_runtime.get()};
        auto [root_after_send, send_chain_key] = derive_root_and_chain(
            m_runtime.get(),
            m_root_key,
            m_send_ratchet_key.secret_key().span(),
            remote_ratchet_key.span()
        );
        m_root_key = std::move(root_after_send);
        m_send_chain.reset();
        m_send_chain.emplace(m_runtime.get(), std::move(send_chain_key));
    }

    /**
     * @brief Derives or retrieves the message key for an authenticated message header.
     *
     * Lookup order: skipped-key cache, current receiving chain, then DH ratchet transition with
     * old-chain skip. Does not perform AEAD verification; caller works on a staged clone.
     */
    [[nodiscard]] SecretKey derive_message_key(const RatchetHeader& header)
    {
        // A delayed message from any chain can be decrypted if its skipped key was cached.
        std::optional<SecretKey> skipped = m_skipped_keys.take(
            SkippedKeyId{header.ratchet_key(), header.message_number()}
        );
        if (skipped.has_value()) {
            return std::move(*skipped);
        }

        // Same receiving chain: numbers below Nr are replays; advance/skip to the target.
        if (m_recv_ratchet_key.has_value()
            && *m_recv_ratchet_key == header.ratchet_key()) {
            if (header.message_number() < m_recv_count) {
                throw io::error::crypto::CryptoError{
                    io::error::crypto::ErrorCode::ReplayDetected,
                    "message was already processed"
                };
            }
            skip_receiving_keys(header.ratchet_key(), header.message_number());
            if (!m_recv_chain) {
                throw io::error::crypto::CryptoError{
                    io::error::crypto::ErrorCode::InvalidMessage,
                    "receiving chain is not initialized"
                };
            }
            if (m_recv_count == std::numeric_limits<std::uint32_t>::max()) {
                throw io::error::crypto::CryptoError{
                    io::error::crypto::ErrorCode::CounterOverflow,
                    "receiving message counter overflow"
                };
            }
            SecretKey message_key = m_recv_chain->advance();
            ++m_recv_count;
            return message_key;
        }

        // New remote ratchet key: finish any old-chain skipped keys up to header.PN first.
        if (m_recv_chain && m_recv_ratchet_key) {
            skip_receiving_keys(
                *m_recv_ratchet_key,
                header.previous_chain_length()
            );
        }
        perform_dh_ratchet(header.ratchet_key());
        skip_receiving_keys(header.ratchet_key(), header.message_number());
        if (!m_recv_chain) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidMessage,
                "receiving chain is not initialized"
            };
        }
        if (m_recv_count == std::numeric_limits<std::uint32_t>::max()) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::CounterOverflow,
                "receiving message counter overflow"
            };
        }
        SecretKey message_key = m_recv_chain->advance();
        ++m_recv_count;
        return message_key;
    }

    std::reference_wrapper<SodiumRuntime> m_runtime;
    RatchetConfig m_config;
    SecretKey m_root_key;
    std::optional<ChainKey> m_send_chain;
    std::optional<ChainKey> m_recv_chain;
    X25519KeyPair m_send_ratchet_key;
    std::optional<PublicKey> m_recv_ratchet_key;
    std::uint32_t m_send_count{0};
    std::uint32_t m_recv_count{0};
    std::uint32_t m_previous_send_count{0};
    SkippedKeyStore m_skipped_keys;
    std::vector<std::byte> m_associated_data;
};

} // namespace crypto
