/**
 * @brief Bounded map of skipped message keys retained for out-of-order decryption.
 *
 * Keys are indexed by `(ratchet_public_key, message_number)`. `take()` removes and returns a stored
 * key so each message key is used at most once. `insert()` rejects duplicates and rejects once
 * capacity is reached; `DoubleRatchet` handles capacity failures by rejecting the message and
 * clearing the session's skipped-key cache.
 *
 * Not internally synchronized; `DoubleRatchet`/`SessionStore` provide session-level exclusion.
 */
export module crypto:skipped_key_store;

import std;
import error;
import :secret_key;
import :skipped_key_id;
import :sodium_runtime;

export namespace crypto {

/** @brief Move-only bounded skipped-message-key store. */
class SkippedKeyStore
{
public:
    /**
     * @brief Creates an empty skipped-key store with a fixed capacity.
     * @param runtime injected crypto runtime.
     * @param max_entries maximum keys retained before `insert()` throws.
     */
    SkippedKeyStore(SodiumRuntime& runtime, std::size_t max_entries) :
        m_runtime{runtime},
        m_capacity{max_entries}
    {
    }

    SkippedKeyStore(const SkippedKeyStore&) = delete;
    SkippedKeyStore& operator=(const SkippedKeyStore&) = delete;
    SkippedKeyStore(SkippedKeyStore&&) noexcept = default;
    SkippedKeyStore& operator=(SkippedKeyStore&&) noexcept = default;
    ~SkippedKeyStore() = default;

    /**
     * @brief Removes and returns a skipped key if present.
     * @param id chain ratchet key and message number.
     * @return Moved key, or `std::nullopt` if absent.
     */
    [[nodiscard]] std::optional<SecretKey> take(const SkippedKeyId& id)
    {
        const auto it = m_keys.find(id);
        if (it == m_keys.end()) {
            return std::nullopt;
        }
        SecretKey key = std::move(it->second);
        m_keys.erase(it);
        return std::optional<SecretKey>{std::move(key)};
    }

    /**
     * @brief Stores a skipped key.
     * @param id chain ratchet key and message number.
     * @param key derived message key moved into the store.
     * @throws CryptoError with `InvalidMessage` on duplicate id or `TooManySkippedKeys` if full.
     */
    void insert(SkippedKeyId id, SecretKey key)
    {
        if (m_keys.contains(id)) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidMessage,
                "duplicate skipped message key"
            };
        }
        if (m_keys.size() >= m_capacity) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::TooManySkippedKeys,
                "skipped message key limit exceeded"
            };
        }
        m_keys.emplace(std::move(id), std::move(key));
    }

    /** @brief Returns whether a skipped key exists for `id`. */
    [[nodiscard]] bool contains(const SkippedKeyId& id) const
    {
        return m_keys.contains(id);
    }

    /** @brief Number of stored skipped keys. */
    [[nodiscard]] std::size_t size() const noexcept
    {
        return m_keys.size();
    }

    /** @brief Configured maximum retained keys. */
    [[nodiscard]] std::size_t capacity() const noexcept
    {
        return m_capacity;
    }

    /**
     * @brief Explicitly duplicates all stored keys for transactional decryption.
     * @return Independent copy of the map and cloned key material.
     */
    [[nodiscard]] SkippedKeyStore clone() const
    {
        SkippedKeyStore copy{m_runtime.get(), m_capacity};
        for (const auto& [id, key]: m_keys) {
            copy.m_keys.emplace(id, key.clone());
        }
        return copy;
    }

    /** @brief Zeroizes and removes every stored skipped key. */
    void clear() noexcept
    {
        m_keys.clear();
    }

private:
    std::reference_wrapper<SodiumRuntime> m_runtime;
    std::size_t m_capacity;
    std::map<SkippedKeyId, SecretKey> m_keys;
};

} // namespace crypto
