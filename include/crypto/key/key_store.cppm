/**
 * @brief Thread-safe key storage for identity keys, signed prekeys, and one-time prekeys.
 *
 * Lifetime and ownership:
 * - Records are stored as `shared_ptr` to immutable key objects so lookups can be returned safely
 *   after releasing the mutex. Old records are zeroized when the last owner drops them.
 * - Signed-prekey rotation keeps exactly two generations: current and previous. During rotation,
 *   old current becomes previous, old previous is dropped, and a new current is generated.
 * - One-time prekeys are single-use. `consume_one_time_prekey()` removes the record atomically;
 *   missing and already-consumed ids both report `KeyNotFound`.
 * - Ids are monotonic per key class. `0` is reserved as the exhausted sentinel and rejected on
 *   allocation; overflow is detected before any key in a batch is generated.
 *
 * All public methods lock the internal mutex. Callers must not hold references to private members.
 */
export module crypto:key_store;

import std;
import error;
import :identity_key_pair;
import :key_store_options;
import :one_time_pre_key;
import :one_time_pre_key_public;
import :pre_key_bundle;
import :public_key;
import :signed_pre_key;
import :signed_pre_key_public;
import :signature;
import :sodium_runtime;
import :x25519_key_pair;

export namespace crypto {

/** @brief Mutex-protected store of local identity and prekey material. */
class KeyStore
{
public:
    /**
     * @brief Creates an empty store configured with capacity and starting id options.
     * @param runtime injected crypto runtime, outlived by this store.
     * @param options key limits and initial monotonic ids.
     */
    KeyStore(SodiumRuntime& runtime, KeyStoreOptions options = {}) :
        m_runtime{runtime},
        m_options{options},
        m_next_signed_prekey_id{options.initial_signed_prekey_id},
        m_next_one_time_prekey_id{options.initial_one_time_prekey_id}
    {
    }

    KeyStore(const KeyStore&) = delete;
    KeyStore& operator=(const KeyStore&) = delete;

    /**
     * @brief Generates and replaces the local identity key pair.
     * @note Any previous identity record is released and zeroized when no longer referenced.
     */
    void generate_identity()
    {
        std::lock_guard lock{m_mutex};
        m_identity = std::make_shared<IdentityKeyPair>(m_runtime.get());
    }

    /**
     * @brief Installs an externally generated/imported identity key pair.
     * @param identity move-only identity key pair.
     */
    void set_identity(IdentityKeyPair identity)
    {
        std::lock_guard lock{m_mutex};
        m_identity = std::make_shared<IdentityKeyPair>(std::move(identity));
    }

    /** @brief Returns whether an identity key pair is installed. */
    [[nodiscard]] bool has_identity() const
    {
        std::lock_guard lock{m_mutex};
        return m_identity != nullptr;
    }

    /**
     * @brief Returns the installed identity key pair.
     * @throws CryptoError with `KeyNotFound` when no identity exists.
     */
    [[nodiscard]] std::shared_ptr<const IdentityKeyPair> identity() const
    {
        std::lock_guard lock{m_mutex};
        if (!m_identity) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::KeyNotFound,
                "identity key is not initialized"
            };
        }
        return m_identity;
    }

    /**
     * @brief Generates a new signed prekey, signs its public key, and rotates generations.
     *
     * The new record becomes current; old current becomes previous; old previous is dropped.
     * The signature is produced with the identity Ed25519 signing key over the new signed-prekey
     * public key bytes.
     *
     * @return Public signed-prekey fields suitable for `PreKeyBundle`.
     * @throws CryptoError with `KeyNotFound` if identity is missing or `KeyIdOverflow` when the id
     *         space is exhausted.
     */
    [[nodiscard]] SignedPreKeyPublic rotate_signed_prekey()
    {
        std::lock_guard lock{m_mutex};
        if (!m_identity) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::KeyNotFound,
                "identity key is not initialized"
            };
        }
        if (m_next_signed_prekey_id == 0) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::KeyIdOverflow,
                "signed prekey id space is exhausted"
            };
        }
        // Ids are monotonic; 0 means the uint32 id space was exhausted.
        const std::uint32_t id = m_next_signed_prekey_id;
        ++m_next_signed_prekey_id;

        // The Ed25519 identity key signs the new signed-prekey public key bytes.
        X25519KeyPair key_pair{m_runtime.get()};
        std::array<std::byte, 64> signature_bytes{};
        m_runtime.get().ed25519_sign(
            m_identity->signing_secret_key().span(),
            key_pair.public_key().span(),
            signature_bytes
        );
        Signature signature{signature_bytes};
        m_runtime.get().zeroize(signature_bytes);

        auto next_key = std::make_shared<SignedPreKey>(
            id,
            std::move(key_pair),
            signature
        );
        SignedPreKeyPublic public_record{
            id,
            next_key->key_pair().public_key(),
            signature
        };

        // Keep exactly current + previous generations; dropping old previous zeroizes it.
        m_previous_signed_prekey = std::move(m_current_signed_prekey);
        m_current_signed_prekey = std::move(next_key);
        return public_record;
    }

    /** @brief Returns public fields for the current signed prekey, if any. */
    [[nodiscard]] std::optional<SignedPreKeyPublic> current_signed_prekey() const
    {
        std::lock_guard lock{m_mutex};
        if (!m_current_signed_prekey) {
            return std::nullopt;
        }
        return SignedPreKeyPublic{
            m_current_signed_prekey->id(),
            m_current_signed_prekey->key_pair().public_key(),
            m_current_signed_prekey->signature()
        };
    }

    /** @brief Returns public fields for the retained previous signed prekey, if any. */
    [[nodiscard]] std::optional<SignedPreKeyPublic> previous_signed_prekey() const
    {
        std::lock_guard lock{m_mutex};
        if (!m_previous_signed_prekey) {
            return std::nullopt;
        }
        return SignedPreKeyPublic{
            m_previous_signed_prekey->id(),
            m_previous_signed_prekey->key_pair().public_key(),
            m_previous_signed_prekey->signature()
        };
    }

    /**
     * @brief Looks up a retained signed prekey by id.
     * @param id signed-prekey identifier from a key-exchange initiation.
     * @return Shared immutable record, or `nullptr` if not current/previous.
     */
    [[nodiscard]] std::shared_ptr<const SignedPreKey> find_signed_prekey(
        std::uint32_t id
    ) const
    {
        std::lock_guard lock{m_mutex};
        if (m_current_signed_prekey && m_current_signed_prekey->id() == id) {
            return m_current_signed_prekey;
        }
        if (m_previous_signed_prekey && m_previous_signed_prekey->id() == id) {
            return m_previous_signed_prekey;
        }
        return nullptr;
    }

    /**
     * @brief Atomically generates a batch of one-time prekeys.
     *
     * The whole batch is checked before generation: capacity overflow or id overflow rejects the
     * request without adding partial keys. Public records are returned for bundle publication;
     * secret records stay in the store until consumed.
     *
     * @param count number of keys to generate; zero returns an empty vector.
     * @return Public one-time-prekey records in id order.
     * @throws CryptoError with `KeyLimitReached` if capacity would be exceeded or `KeyIdOverflow`
     *         if the monotonic id range would wrap.
     */
    [[nodiscard]] std::vector<OneTimePreKeyPublic> generate_one_time_prekeys(
        std::size_t count
    )
    {
        std::lock_guard lock{m_mutex};
        if (count == 0) {
            return {};
        }
        if (count > m_options.max_one_time_prekeys
            || m_one_time_prekeys.size() > m_options.max_one_time_prekeys - count) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::KeyLimitReached,
                "one-time prekey limit would be exceeded"
            };
        }
        if (m_next_one_time_prekey_id == 0) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::KeyIdOverflow,
                "one-time prekey id space is exhausted"
            };
        }
        const std::uint64_t first_id = m_next_one_time_prekey_id;
        const std::uint64_t last_id = first_id + static_cast<std::uint64_t>(count) - 1;
        if (last_id > std::numeric_limits<std::uint32_t>::max()) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::KeyIdOverflow,
                "one-time prekey id space is exhausted"
            };
        }

        // Generate the whole batch into temporaries before publishing to the map so failures
        // leave the store unchanged.
        std::vector<std::pair<std::uint32_t, std::shared_ptr<OneTimePreKey>>> generated;
        generated.reserve(count);
        std::vector<OneTimePreKeyPublic> public_records;
        public_records.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            const auto id = static_cast<std::uint32_t>(first_id + i);
            auto record = std::make_shared<OneTimePreKey>(
                id,
                X25519KeyPair{m_runtime.get()}
            );
            public_records.emplace_back(id, record->key_pair().public_key());
            generated.emplace_back(id, std::move(record));
        }
        for (auto& [id, record]: generated) {
            m_one_time_prekeys.emplace(id, std::move(record));
        }
        const std::uint64_t next_id = last_id + 1;
        m_next_one_time_prekey_id =
            next_id > std::numeric_limits<std::uint32_t>::max()
                ? 0
                : static_cast<std::uint32_t>(next_id);
        return public_records;
    }

    /**
     * @brief Removes and returns one-time prekey secret material exactly once.
     * @param id one-time-prekey identifier.
     * @return Secret record owned by the caller; zeroized when dropped.
     * @throws CryptoError with `KeyNotFound` if missing or already consumed.
     */
    [[nodiscard]] std::shared_ptr<OneTimePreKey> consume_one_time_prekey(
        std::uint32_t id
    )
    {
        std::lock_guard lock{m_mutex};
        const auto it = m_one_time_prekeys.find(id);
        if (it == m_one_time_prekeys.end()) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::KeyNotFound,
                "one-time prekey is missing or already consumed"
            };
        }
        // Remove before returning: the next lookup for this id reports KeyNotFound.
        auto record = std::move(it->second);
        m_one_time_prekeys.erase(it);
        return record;
    }

    /** @brief Number of unconsumed one-time prekeys currently stored. */
    [[nodiscard]] std::size_t available_one_time_prekeys() const
    {
        std::lock_guard lock{m_mutex};
        return m_one_time_prekeys.size();
    }

    /**
     * @brief Builds a public bundle for local identity and current signed prekey.
     * @param one_time_prekey_id optional unconsumed one-time-prekey id to include.
     * @return Bundle containing identity signing key, current signed prekey, and optional OPK.
     * @throws CryptoError with `KeyNotFound` if identity/current signed prekey is missing or the
     *         requested one-time prekey is unavailable.
     */
    [[nodiscard]] PreKeyBundle local_bundle(
        std::optional<std::uint32_t> one_time_prekey_id = {}
    ) const
    {
        std::lock_guard lock{m_mutex};
        if (!m_identity) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::KeyNotFound,
                "identity key is not initialized"
            };
        }
        if (!m_current_signed_prekey) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::KeyNotFound,
                "signed prekey is not initialized"
            };
        }
        std::optional<OneTimePreKeyPublic> one_time;
        if (one_time_prekey_id.has_value()) {
            const auto it = m_one_time_prekeys.find(*one_time_prekey_id);
            if (it == m_one_time_prekeys.end()) {
                throw io::error::crypto::CryptoError{
                    io::error::crypto::ErrorCode::KeyNotFound,
                    "one-time prekey is not available"
                };
            }
            one_time.emplace(
                it->second->id(),
                it->second->key_pair().public_key()
            );
        }
        return PreKeyBundle{
            m_identity->signing_public_key(),
            SignedPreKeyPublic{
                m_current_signed_prekey->id(),
                m_current_signed_prekey->key_pair().public_key(),
                m_current_signed_prekey->signature()
            },
            std::move(one_time)
        };
    }

    /**
     * @brief Drops all records, clears prekey maps, and resets id counters to options defaults.
     * @note Zeroization happens when dropped shared records have no external owners.
     */
    void clear() noexcept
    {
        std::lock_guard lock{m_mutex};
        m_identity.reset();
        m_current_signed_prekey.reset();
        m_previous_signed_prekey.reset();
        m_one_time_prekeys.clear();
        m_next_signed_prekey_id = m_options.initial_signed_prekey_id;
        m_next_one_time_prekey_id = m_options.initial_one_time_prekey_id;
    }

private:
    std::reference_wrapper<SodiumRuntime> m_runtime;
    KeyStoreOptions m_options;
    mutable std::mutex m_mutex;
    std::shared_ptr<const IdentityKeyPair> m_identity;
    std::shared_ptr<const SignedPreKey> m_current_signed_prekey;
    std::shared_ptr<const SignedPreKey> m_previous_signed_prekey;
    std::map<std::uint32_t, std::shared_ptr<OneTimePreKey>> m_one_time_prekeys;
    std::uint32_t m_next_signed_prekey_id;
    std::uint32_t m_next_one_time_prekey_id;
};

} // namespace crypto
