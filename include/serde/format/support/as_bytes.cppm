module;

export module serde:support_as_bytes;

import std;

export namespace serde::support {

/** @brief Copies text into transport bytes. */
[[nodiscard]] inline std::vector<std::byte> as_bytes(std::string_view text)
{
    std::vector<std::byte> bytes(text.size());
    std::ranges::transform(
        text,
        bytes.begin(),
        [](char character) noexcept
        {
            return static_cast<std::byte>(character);
        }
    );
    return bytes;
}

} // namespace serde::support
