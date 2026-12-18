/**
 * @brief Configuration for `KeyStore` capacity and monotonic key id ranges.
 */
export module crypto:key_store_options;

import std;

export namespace crypto {

/** @brief KeyStore limits and starting id values. */
struct KeyStoreOptions
{
    /** @brief Maximum number of unconsumed one-time prekeys retained at once. */
    std::size_t max_one_time_prekeys{1'000};

    /** @brief First id assigned by `generate_one_time_prekeys`; `0` means exhausted. */
    std::uint32_t initial_one_time_prekey_id{1};

    /** @brief First id assigned by `rotate_signed_prekey`; `0` means exhausted. */
    std::uint32_t initial_signed_prekey_id{1};
};

} // namespace crypto
