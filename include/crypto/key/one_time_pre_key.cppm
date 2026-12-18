/**
 * @brief Secret one-time prekey record owned by a `KeyStore`.
 *
 * Removed from the store on first use and returned to the key-exchange caller. The record is
 * move-only; dropping it zeroizes the secret key. A consumed id is never reused because store id
 * allocation is monotonic and rejects wrap-around.
 */
export module crypto:one_time_pre_key;

import :x25519_key_pair;

export namespace crypto {

/** @brief Move-only one-time prekey record with id and X25519 key pair. */
class OneTimePreKey
{
public:
    /** @brief Wraps an id and generated X25519 key pair. */
    OneTimePreKey(std::uint32_t id, X25519KeyPair key_pair) :
        m_id{id},
        m_key_pair{std::move(key_pair)}
    {
    }

    OneTimePreKey(const OneTimePreKey&) = delete;
    OneTimePreKey& operator=(const OneTimePreKey&) = delete;
    OneTimePreKey(OneTimePreKey&&) noexcept = default;
    OneTimePreKey& operator=(OneTimePreKey&&) noexcept = default;
    ~OneTimePreKey() = default;

    /** @brief One-time-prekey identifier. */
    [[nodiscard]] std::uint32_t id() const noexcept
    {
        return m_id;
    }

    /** @brief X25519 key pair consumed during key agreement. */
    [[nodiscard]] const X25519KeyPair& key_pair() const noexcept
    {
        return m_key_pair;
    }

    /** @brief Explicitly duplicates the record and its secret key. */
    [[nodiscard]] OneTimePreKey clone() const
    {
        return OneTimePreKey{m_id, m_key_pair.clone()};
    }

    /** @brief Zeroizes the key pair and clears id. */
    void clear() noexcept
    {
        m_id = 0;
        m_key_pair.clear();
    }

private:
    std::uint32_t m_id;
    X25519KeyPair m_key_pair;
};

} // namespace crypto
