/**
 * @brief Lookup key for a skipped message key: sender ratchet public key plus message number.
 *
 * Including the ratchet public key lets delayed messages from an older DH chain remain decryptable
 * after the session has moved to a newer ratchet key, while preventing number collisions between
 * different chains.
 */
export module crypto:skipped_key_id;

import std;
import :public_key;

export namespace crypto {

/** @brief Value key `(ratchet_key, message_number)` for skipped-key storage. */
class SkippedKeyId
{
public:
    /** @brief Wraps ratchet public key and message number. */
    SkippedKeyId(PublicKey ratchet_key, std::uint32_t message_number) :
        m_ratchet_key{std::move(ratchet_key)},
        m_message_number{message_number}
    {
    }

    /** @brief Ratchet public key identifying the chain. */
    [[nodiscard]] const PublicKey& ratchet_key() const noexcept
    {
        return m_ratchet_key;
    }

    /** @brief Message number within that chain. */
    [[nodiscard]] std::uint32_t message_number() const noexcept
    {
        return m_message_number;
    }

    auto operator<=>(const SkippedKeyId&) const noexcept = default;

private:
    PublicKey m_ratchet_key;
    std::uint32_t m_message_number;
};

} // namespace crypto
