export module utils_encode;

import std;

export namespace utils::encode {

/**
 * @brief Percent-encodes a byte range for safe embedding in a URL.
 * @note `A-Za-z0-9-._~` pass through; everything else becomes `%XX`.
 * @note A free function, unlike the class-only convention most of this codebase uses.
 * @tparam Range an input range whose elements convert to `unsigned char`.
 * @param range the bytes to encode.
 * @return the percent-encoded string.
 */
template<std::ranges::input_range Range>
    requires std::convertible_to<std::ranges::range_value_t<Range>, unsigned char>
[[nodiscard]] std::string url_encode(Range&& range)
{
    static constexpr std::string_view HEX = "0123456789ABCDEF";
    std::string out;
    // Reserve up front when the range knows its own size, saves a few reallocs.
    if constexpr (std::ranges::sized_range<Range>) {
        out.reserve(std::ranges::size(range));
    }
    // Walk every byte — unreserved characters pass through as-is, everything else gets
    // `%`-escaped as two hex digits.
    for (auto elem: std::forward<Range>(range)) {
        const auto BYTE = static_cast<unsigned char>(elem);
        if ((BYTE >= 'A' && BYTE <= 'Z') || (BYTE >= 'a' && BYTE <= 'z') ||
            (BYTE >= '0' && BYTE <= '9') || BYTE == '-' || BYTE == '.' || BYTE == '_' ||
            BYTE == '~') {
            out += static_cast<char>(BYTE);
        } else {
            out += '%';
            out +=
                HEX[(BYTE >> 4) & 0xF]; // FIXME(clang-tidy): unchecked operator[], consider .at()
            out += HEX[BYTE & 0xF];     // FIXME(clang-tidy): unchecked operator[], consider .at()
        }
    }
    return out;
}

/**
 * @brief Base64-encodes a byte range with the standard alphabet and `=` padding.
 * @note A free function too, same class-only convention mismatch as `url_encode()`.
 * @tparam Range an input range whose elements convert to `unsigned char`.
 * @param range the bytes to encode.
 * @return the base64-encoded string.
 */
template<std::ranges::input_range Range>
    requires std::convertible_to<std::ranges::range_value_t<Range>, unsigned char>
[[nodiscard]] std::string base64_encode(Range&& range)
{
    static constexpr std::string_view TABLE =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    if constexpr (std::ranges::sized_range<Range>) {
        out.reserve(4 * ((std::ranges::size(range) + 2) / 3));
    }
    std::uint32_t val = 0;
    int bits = 0;
    // Buffer incoming bytes 8 bits at a time into `val`, draining 6-bit groups out into base64
    // characters as soon as there's enough accumulated to do so.
    for (auto elem: std::forward<Range>(range)) {
        const auto BYTE = static_cast<unsigned char>(elem);
        val = (val << 8) | BYTE;
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            out += TABLE[(val >> bits) & 0x3F]; // FIXME(clang-tidy): unchecked operator[],
                                                // consider .at()
        }
    }
    // Leftover bits (1 or 2 bytes' worth) still need to go out as one more character, then pad
    // with `=` up to a multiple of 4.
    if (bits > 0) {
        out += TABLE[(val << (6 - bits)) & 0x3F]; // FIXME(clang-tidy): unchecked operator[],
                                                  // consider .at()
        while (out.size() % 4 != 0) {
            out += '=';
        }
    }
    return out;
}

} // namespace utils::encode
