export module crypto:key_exchange_initiation;

import std;
import :public_key;
import error;

export namespace crypto {

class KeyExchangeInitiation
{
public:
    KeyExchangeInitiation(
        PublicKey initiator_identity_signing_key,
        PublicKey initiator_ephemeral_key,
        std::uint32_t signed_pre_key_id,
        std::optional<std::uint32_t> one_time_pre_key_id
    ) :
        m_initiator_identity_signing_key{std::move(initiator_identity_signing_key)},
        m_initiator_ephemeral_key{std::move(initiator_ephemeral_key)},
        m_signed_pre_key_id{signed_pre_key_id},
        m_one_time_pre_key_id{one_time_pre_key_id}
    {
    }

    [[nodiscard]] const PublicKey& initiator_identity_signing_key() const noexcept
    {
        return m_initiator_identity_signing_key;
    }

    [[nodiscard]] const PublicKey& initiator_ephemeral_key() const noexcept
    {
        return m_initiator_ephemeral_key;
    }

    [[nodiscard]] std::uint32_t signed_pre_key_id() const noexcept
    {
        return m_signed_pre_key_id;
    }

    [[nodiscard]] std::optional<std::uint32_t> one_time_pre_key_id() const noexcept
    {
        return m_one_time_pre_key_id;
    }

    [[nodiscard]] std::vector<std::byte> serialize() const
    {
        const bool has_one_time = m_one_time_pre_key_id.has_value();
        const std::size_t total_size = 1 + 32 + 32 + 4 + 1 + (has_one_time ? 4 : 0);
        std::vector<std::byte> out;
        out.reserve(total_size);
        out.push_back(std::byte{1});
        const auto identity = m_initiator_identity_signing_key.span();
        out.insert(out.end(), identity.begin(), identity.end());
        const auto ephemeral = m_initiator_ephemeral_key.span();
        out.insert(out.end(), ephemeral.begin(), ephemeral.end());

        auto append_u32 = [&out](std::uint32_t value)
        {
            out.push_back(static_cast<std::byte>((value >> 24U) & 0xffU));
            out.push_back(static_cast<std::byte>((value >> 16U) & 0xffU));
            out.push_back(static_cast<std::byte>((value >> 8U) & 0xffU));
            out.push_back(static_cast<std::byte>(value & 0xffU));
        };

        append_u32(m_signed_pre_key_id);
        out.push_back(has_one_time ? std::byte{1} : std::byte{0});
        if (has_one_time) {
            append_u32(*m_one_time_pre_key_id);
        }
        return out;
    }

    [[nodiscard]] static KeyExchangeInitiation parse(std::span<const std::byte> bytes)
    {
        if (bytes.size() < 70 || std::to_integer<unsigned>(bytes[0]) != 1U) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidMessage,
                "malformed key exchange initiation"
            };
        }
        const unsigned one_time_flag = std::to_integer<unsigned>(bytes[69]);
        if (one_time_flag > 1U) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidMessage,
                "malformed key exchange initiation flag"
            };
        }
        const bool has_one_time = one_time_flag == 1U;
        const std::size_t expected_size = has_one_time ? 74 : 70;
        if (bytes.size() != expected_size) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidMessage,
                "malformed key exchange initiation length"
            };
        }

        auto read_u32 = [bytes](std::size_t offset) -> std::uint32_t
        {
            return (std::to_integer<std::uint32_t>(bytes[offset]) << 24U)
                 | (std::to_integer<std::uint32_t>(bytes[offset + 1]) << 16U)
                 | (std::to_integer<std::uint32_t>(bytes[offset + 2]) << 8U)
                 | std::to_integer<std::uint32_t>(bytes[offset + 3]);
        };

        PublicKey identity{bytes.subspan(1, 32)};
        PublicKey ephemeral{bytes.subspan(33, 32)};
        const std::uint32_t signed_pre_key_id = read_u32(65);
        std::optional<std::uint32_t> one_time_pre_key_id;
        if (has_one_time) {
            one_time_pre_key_id = read_u32(70);
        }
        return KeyExchangeInitiation{
            std::move(identity),
            std::move(ephemeral),
            signed_pre_key_id,
            one_time_pre_key_id
        };
    }

private:
    PublicKey m_initiator_identity_signing_key;
    PublicKey m_initiator_ephemeral_key;
    std::uint32_t m_signed_pre_key_id;
    std::optional<std::uint32_t> m_one_time_pre_key_id;
};

} // namespace crypto
