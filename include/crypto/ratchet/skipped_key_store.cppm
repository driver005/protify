export module crypto:skipped_key_store;

import std;
import error;
import :secret_key;
import :skipped_key_id;
import :sodium_runtime;

export namespace crypto {

class SkippedKeyStore
{
public:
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

    [[nodiscard]] bool contains(const SkippedKeyId& id) const
    {
        return m_keys.contains(id);
    }

    [[nodiscard]] std::size_t size() const noexcept
    {
        return m_keys.size();
    }

    [[nodiscard]] std::size_t capacity() const noexcept
    {
        return m_capacity;
    }

    [[nodiscard]] SkippedKeyStore clone() const
    {
        SkippedKeyStore copy{m_runtime.get(), m_capacity};
        for (const auto& [id, key]: m_keys) {
            copy.m_keys.emplace(id, key.clone());
        }
        return copy;
    }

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
