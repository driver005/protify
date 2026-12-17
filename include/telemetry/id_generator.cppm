export module telemetry:id_generator;

import std;

export namespace telemetry {

/** @brief Thread-safe random trace/span id generator owned by one Telemetry service. */
class IdGenerator
{
public:
    IdGenerator() :
        m_rng{std::random_device{}()}
    {
    }

    /** @brief Generates a random 16-byte trace id. */
    [[nodiscard]] std::array<std::byte, 16> trace_id()
    {
        std::scoped_lock lock(m_mutex);
        std::array<std::byte, 16> id{};
        auto hi = to_bytes(m_rng());
        auto lo = to_bytes(m_rng());
        std::ranges::copy(hi, id.begin());
        std::ranges::copy(lo, id.begin() + 8);
        return id;
    }

    /** @brief Generates a random 8-byte span id. */
    [[nodiscard]] std::array<std::byte, 8> span_id()
    {
        std::scoped_lock lock(m_mutex);
        return to_bytes(m_rng());
    }

private:
    /** @brief Packs a 64-bit value into 8 big-endian bytes. */
    [[nodiscard]] std::array<std::byte, 8> to_bytes(std::uint64_t value) const noexcept
    {
        std::array<std::byte, 8> out{};
        for (int i = 0; i < 8; ++i) {
            out[static_cast<std::size_t>(i)] =
                static_cast<std::byte>((value >> (8 * (7 - i))) & 0xFFU);
        }
        return out;
    }

    std::mutex m_mutex;
    std::mt19937_64 m_rng;
};

} // namespace telemetry
