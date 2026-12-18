/**
 * @brief Per-session bounds for out-of-order handling and message sizes.
 *
 * - `max_skip`: maximum messages skipped in one gap before rejecting a message.
 * - `max_stored_skipped_keys`: maximum skipped message keys retained for one session.
 * - `max_message_size`: maximum serialized `RatchetMessage` size (minimum 80 bytes for header,
 *   nonce, and AEAD tag).
 */
export module crypto:ratchet_config;

import std;
import error;

export namespace crypto {

/** @brief Validated ratchet resource limits. */
struct RatchetConfig
{
    /** @brief Maximum skipped-message gap allowed in a single chain advance. */
    std::size_t max_skip{1'000};

    /** @brief Maximum skipped message keys retained by one session. */
    std::size_t max_stored_skipped_keys{1'000};

    /** @brief Maximum serialized message bytes, including header/nonce/tag overhead. */
    std::size_t max_message_size{1'048'576};

    /**
     * @brief Ensures all configured bounds are usable.
     * @throws CryptoError with `InvalidArgument` if a limit is zero or message size is below
     *         fixed overhead (80 bytes).
     */
    void validate() const
    {
        if (max_skip == 0 || max_stored_skipped_keys == 0 || max_message_size < 80) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidArgument,
                "ratchet limits must be positive and message size must fit overhead"
            };
        }
    }
};

} // namespace crypto
