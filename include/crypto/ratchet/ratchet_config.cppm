export module crypto:ratchet_config;

import std;
import error;

export namespace crypto {

struct RatchetConfig
{
    std::size_t max_skip{1'000};
    std::size_t max_stored_skipped_keys{1'000};
    std::size_t max_message_size{1'048'576};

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
