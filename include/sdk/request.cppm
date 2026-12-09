export module protify:request;

import std;
import interfaces;
import :types;

export namespace protify {

/**
 * @brief Thin, read-only view over an inbound request passed to a route handler.
 * @note Valid only for the duration of the handler call; the request is borrowed.
 */
class Request
{
public:
    explicit Request(interfaces::io::IRequest& request) noexcept :
        m_request{request}
    {
    }

    /**
     * @brief The parsed HTTP method.
     * @return the method enum, or `Method::UNKNOWN` for an unrecognized verb.
     */
    [[nodiscard]] Method method() const noexcept
    {
        return interfaces::io::types::MethodCodec::parse(m_request.get_method());
    }

    /**
     * @brief The raw method string as it arrived on the wire.
     * @return the wire method.
     */
    [[nodiscard]] std::string_view method_text() const noexcept
    {
        return m_request.get_method();
    }

    /**
     * @brief The request path, query string included.
     * @return the path.
     */
    [[nodiscard]] std::string_view path() const noexcept
    {
        return m_request.get_path();
    }

    /**
     * @brief Looks up a request header by name.
     * @param name the header name to look up.
     * @return the value, or an empty view when absent.
     */
    [[nodiscard]] std::string_view header(std::string_view name) const noexcept
    {
        return m_request.find_header(name);
    }

    /**
     * @brief Looks up a request header by interned token.
     * @param token the interned header token.
     * @return the value, or an empty view when absent.
     */
    [[nodiscard]] std::string_view header(Token token) const noexcept
    {
        return m_request.find_header(token);
    }

    /**
     * @brief Materializes the request body as text.
     * @return a copy of the body bytes read as characters.
     */
    [[nodiscard]] std::string body() const
    {
        return m_request.body_as_string();
    }

    /**
     * @brief The HTTP/2 stream id this request arrived on.
     * @return the stream id.
     */
    [[nodiscard]] std::uint32_t stream_id() const noexcept
    {
        return m_request.get_stream_id();
    }

    /**
     * @brief Escape hatch: the underlying protocol request.
     * @return the wrapped request.
     */
    [[nodiscard]] interfaces::io::IRequest& raw() noexcept
    {
        return m_request;
    }

private:
    interfaces::io::IRequest& m_request;
};

} // namespace protify
