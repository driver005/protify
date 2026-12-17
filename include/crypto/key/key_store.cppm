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

class KeyStore
{
public:
    KeyStore(SodiumRuntime& runtime, KeyStoreOptions options = {}) :
        m_runtime{runtime},
        m_options{options},
        m_next_signed_prekey_id{options.initial_signed_prekey_id},
        m_next_one_time_prekey_id{options.initial_one_time_prekey_id}
    {
    }

    KeyStore(const KeyStore&) = delete;
    KeyStore& operator=(const KeyStore&) = delete;

    void generate_identity()
    {
        std::lock_guard lock{m_mutex};
        m_identity = std::make_shared<IdentityKeyPair>(m_runtime.get());
    }

    void set_identity(IdentityKeyPair identity)
    {
        std::lock_guard lock{m_mutex};
        m_identity = std::make_shared<IdentityKeyPair>(std::move(identity));
    }

    [[nodiscard]] bool has_identity() const
    {
        std::lock_guard lock{m_mutex};
        return m_identity != nullptr;
    }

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
        const std::uint32_t id = m_next_signed_prekey_id;
        ++m_next_signed_prekey_id;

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

        m_previous_signed_prekey = std::move(m_current_signed_prekey);
        m_current_signed_prekey = std::move(next_key);
        return public_record;
    }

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
        auto record = std::move(it->second);
        m_one_time_prekeys.erase(it);
        return record;
    }

    [[nodiscard]] std::size_t available_one_time_prekeys() const
    {
        std::lock_guard lock{m_mutex};
        return m_one_time_prekeys.size();
    }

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
