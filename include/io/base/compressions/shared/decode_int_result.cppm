export module io_base_compressions:decode_int_result;

import std;

export namespace io::shared_codec {

template<std::unsigned_integral UInt = std::uint32_t>
class DecodeIntResult
{
public:
    /**
     * @brief Bundles a decoded integer with its prefix metadata and byte count.
     * @param value decoded integer.
     * @param prefix_bits representation bits above the prefix; valid when `PrefixOffset > 0`.
     * @param consumed bytes the decode used, or 0 when the caller tracks position itself.
     */
    DecodeIntResult(UInt value, std::uint8_t prefix_bits, std::size_t consumed = 0) :
        m_value{value},
        m_prefix_bits{prefix_bits},
        m_consumed{consumed}
    {
    }

    /** @brief Trivial destructor; only plain values are owned. */
    ~DecodeIntResult() = default;
    /** @brief Trivially copyable; plain value types only. */
    DecodeIntResult(const DecodeIntResult&) = default;
    /** @brief Trivially copy-assignable; plain value types only. */
    DecodeIntResult& operator=(const DecodeIntResult&) = default;
    /** @brief Trivially movable; plain value types only. */
    DecodeIntResult(DecodeIntResult&&) noexcept = default;
    /** @brief Trivially move-assignable; plain value types only. */
    DecodeIntResult& operator=(DecodeIntResult&&) noexcept = default;

    /** @brief Returns the decoded integer. */
    [[nodiscard]] constexpr UInt value() const noexcept
    {
        return m_value;
    }

    /** @brief Returns bytes consumed, or 0 when position is tracked externally. */
    [[nodiscard]] constexpr std::size_t consumed() const noexcept
    {
        return m_consumed;
    }

    /**
     * @brief Reports the HPACK never-indexed bit.
     * @return true when set.
     */
    [[nodiscard]] constexpr bool is_never_indexed() const noexcept
    {
        return (m_prefix_bits & 0x02) != 0;
    }

    /**
     * @brief Reports the static-table metadata bit.
     * @return true when set.
     */
    [[nodiscard]] constexpr bool is_static() const noexcept
    {
        return (m_prefix_bits & 0x01) != 0;
    }

private:
    UInt m_value;
    std::uint8_t m_prefix_bits;
    std::size_t m_consumed;
};

} // namespace io::shared_codec
