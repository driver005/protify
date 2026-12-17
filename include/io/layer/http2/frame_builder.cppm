module;
#include <cstddef>
#include <iterator>
#include <print>
#include <ranges>
#include <utility>
export module io_layer_http2:frame_builder;

import std;
import io_types;
import error;
import io_base_compressions;
import telemetry;
import shared;
import :consts;


export namespace io::layer::http2 {

template<types::FrameRole Role>
class FrameBuilder
{
public:
    /**
     * @brief Zeroed builder: type DATA, no payload. Not a frame yet.
     */
    FrameBuilder(telemetry::TelemetryRef telemetry = {}) :
        m_telemetry{telemetry}
    {
    }

    /**
     * @brief Builder chain: sets the frame type.
     * @param type the type to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    FrameBuilder&& add_type(types::FrameType type) && noexcept
    {
        m_telemetry.debug("FrameBuilder", "type={}", type);

        m_type = type;
        return std::move(*this);
    }

    /**
     * @brief Builder chain: sets the raw flags byte.
     * @param flags the flags to set.
     * @return `*this`, moved, so the chain keeps going.
     */
    FrameBuilder&& add_flags(std::uint8_t flags) && noexcept
    {
        m_telemetry.debug("FrameBuilder", "flags={}", flags);

        m_flags = flags;
        return std::move(*this);
    }

    /**
     * @brief Builder chain: sets the stream id, clipping the reserved high bit.
     * @param stream_id the stream id to set; only the low 31 bits survive.
     * @return `*this`, moved, so the chain keeps going.
     */
    FrameBuilder&& add_stream_id(std::uint32_t stream_id) && noexcept
    {
        m_telemetry.debug("FrameBuilder", "stream_id={}", stream_id);

        m_stream_id = stream_id & 0x7F'FF'FF'FF;
        return std::move(*this);
    }

    /**
     * @brief Builder chain: appends bytes onto the payload; repeat calls keep appending.
     * @warning `noexcept`, but `append_range` can throw `std::bad_alloc`; kept as-is for now.
     * @tparam R a forward range whose value type is `std::byte`.
     * @param payload the bytes to append.
     * @return `*this`, moved, so the chain keeps going.
     */
    template<std::ranges::forward_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    // FIXME(clang-tidy): bugprone-exception-escape — append_range may throw (bad_alloc) inside a
    // noexcept function; leaving noexcept as-is since removing it would change this builder's
    // exception-safety contract without a confirmed-safe rework.
    FrameBuilder&& add_payload(R&& payload) && noexcept
    {
        m_payload.append_range(std::forward<R>(payload));
        m_telemetry.debug("FrameBuilder", "payload size={}", m_payload.size());
        return std::move(*this);
    }

    /**
     * @brief Terminal builder call: hands back the finished builder, no extra logic.
     * @return `*this`, moved out to the caller as the finished builder.
     */
    FrameBuilder&& build() &&
    {
        m_telemetry.debug("FrameBuilder", "build");
        return std::move(*this);
    }

    /**
     * @brief Lvalue `add_payload()`: appends bytes onto an existing builder in place.
     * @warning `noexcept`, but `append_range` can throw `std::bad_alloc`.
     * @tparam R a forward range whose value type is `std::byte`.
     * @param payload the bytes to append.
     */
    template<std::ranges::forward_range R>
        requires std::same_as<std::ranges::range_value_t<R>, std::byte>
    void expand_payload(R&& payload) noexcept
    {
        m_payload.append_range(std::forward<R>(payload));
        m_telemetry.debug("FrameBuilder", "payload total={}", m_payload.size());
    }

    /**
     * @brief Total wire size: header plus payload.
     * @return `HEADER_SIZE` (9) plus the current payload size.
     */
    [[nodiscard]] std::size_t get_size() const noexcept
    {
        return HEADER_SIZE + m_payload.size();
    }

    /**
     * @brief Read-only view over the accumulated payload bytes.
     * @return the payload bytes.
     */
    [[nodiscard]] std::span<const std::byte> get_payload() const noexcept
    {
        return m_payload;
    }

    /**
     * @brief The payload length.
     * @return the current payload size in bytes.
     */
    [[nodiscard]] std::size_t get_length() const noexcept
    {
        return m_payload.size();
    }

    /**
     * @brief The frame type.
     * @return the frame type.
     */
    [[nodiscard]] types::FrameType get_type() const noexcept
    {
        return m_type;
    }

    /**
     * @brief The raw flags byte.
     * @return the flags byte.
     */
    [[nodiscard]] std::uint8_t get_flags() const noexcept
    {
        return m_flags;
    }

    /**
     * @brief The stream id.
     * @return the stream id, already masked to 31 bits.
     */
    [[nodiscard]] std::uint32_t get_stream_id() const noexcept
    {
        return m_stream_id;
    }

private:
    telemetry::TelemetryRef m_telemetry;
    types::FrameType m_type{types::FrameType::DATA};
    std::uint8_t m_flags{0};
    std::uint32_t m_stream_id{0};
    std::vector<std::byte> m_payload;
};

} // namespace io::layer::http2
