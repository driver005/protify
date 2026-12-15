module;

export module serde:support_as_text;

import std;

export namespace serde::support {

/** @brief Copies transport bytes into text. */
[[nodiscard]] inline std::string as_text(std::span<const std::byte> bytes)
{
    std::string text(bytes.size(), '\0');
    std::ranges::transform(
        bytes,
        text.begin(),
        [](std::byte byte) noexcept
        {
            return static_cast<char>(byte);
        }
    );
    return text;
}

} // namespace serde::support
