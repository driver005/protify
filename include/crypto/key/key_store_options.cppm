export module crypto:key_store_options;

import std;

export namespace crypto {

struct KeyStoreOptions
{
    std::size_t max_one_time_prekeys{1'000};
    std::uint32_t initial_one_time_prekey_id{1};
    std::uint32_t initial_signed_prekey_id{1};
};

} // namespace crypto
