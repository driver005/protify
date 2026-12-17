export module error:table_size_error;

import std;
import :decode_error;

export namespace io::error::http {

// Dynamic table size update exceeds the acknowledged limit
class TableSizeError : public DecodeError
{
public:
    /**
     * @brief Builds an error for a dynamic table resize past the agreed limit.
     * @param requested the table size the peer asked for.
     * @param limit the acknowledged maximum size that got exceeded.
     */
    TableSizeError(std::size_t requested, std::size_t limit) :
        DecodeError{std::format(
            "hpack: table size update {} exceeds acknowledged limit {}",
            requested,
            limit
        )},
        m_requested{requested},
        m_limit{limit}
    {
    }

    /**
     * @brief Gets the table size that was requested.
     * @return the requested size.
     */
    [[nodiscard]] std::size_t requested() const noexcept
    {
        return m_requested;
    }

    /**
     * @brief Gets the acknowledged limit that got exceeded.
     * @return the size limit.
     */
    [[nodiscard]] std::size_t limit() const noexcept
    {
        return m_limit;
    }

private:
    std::size_t m_requested;
    std::size_t m_limit;
};


} // namespace io::error::http
