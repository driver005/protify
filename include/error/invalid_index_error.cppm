export module error:invalid_index_error;

import std;
import :decode_error;

export namespace io::error::http {

// Invalid index — index 0 or index beyond table size
template<std::unsigned_integral UInt = std::uint32_t>
class InvalidIndexError : public DecodeError
{
public:
    /**
     * @brief Builds an error for an HPACK index that is zero or past the table.
     * @param index the offending index.
     */
    explicit InvalidIndexError(UInt index) :
        DecodeError{std::format("hpack: invalid index {}", index)},
        m_index{index}
    {
    }

    /**
     * @brief Gets the out-of-range index that triggered this error.
     * @return the offending index.
     */
    [[nodiscard]] std::size_t index() const noexcept
    {
        return m_index;
    }

private:
    std::size_t m_index;
};


} // namespace io::error::http
