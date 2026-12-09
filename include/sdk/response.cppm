export module protify:response;

import std;
import interfaces;
import :types;

export namespace protify {

/**
 * @brief Builder-style response writer handed to a route handler.
 * @note Setting status, headers, or body flushes nothing; `send()` does.
 * @note The SDK sends automatically if the handler returns without calling `send()`.
 */
class Response
{
public:
    Response(interfaces::io::IResponse& response, std::function<void()> send) :
        m_response{response},
        m_send{std::move(send)}
    {
    }

    /**
     * @brief Sets the status code.
     * @param status the status to store.
     * @return `*this`, for chaining.
     */
    Response& status(Status status) &
    {
        m_response.set_status(status);
        return *this;
    }

    /**
     * @brief Sets a header by name.
     * @param name the header name.
     * @param value the header value.
     * @return `*this`, for chaining.
     */
    Response& header(std::string_view name, std::string_view value) &
    {
        m_response.set_header(name, value);
        return *this;
    }

    /**
     * @brief Sets a header by interned token.
     * @param token the header token.
     * @param value the header value.
     * @return `*this`, for chaining.
     */
    Response& header(Token token, std::string_view value) &
    {
        m_response.set_header(token, value);
        return *this;
    }

    /**
     * @brief Installs a raw body without sending anything.
     * @param body the body bytes.
     * @return `*this`, for chaining.
     */
    Response& body(std::string_view body) &
    {
        std::vector<std::byte> bytes;
        bytes.reserve(body.size());
        for (const char character: body) {
            bytes.push_back(static_cast<std::byte>(character));
        }
        m_response.set_body(std::move(bytes));
        return *this;
    }

    /**
     * @brief Sets a `text/plain` body and sends the response.
     * @param body the text to send.
     * @note Overrides whatever status was set earlier with `200 OK`.
     * @return `*this`, for chaining.
     */
    Response& text(std::string_view body) &
    {
        m_response.set_status(Status::OK);
        m_response.set_header(Token::CONTENT_TYPE, "text/plain; charset=utf-8");
        this->body(body);
        send();
        return *this;
    }

    /**
     * @brief Sets an `application/json` body and sends the response.
     * @param body the JSON text to send.
     * @note Overrides whatever status was set earlier with `200 OK`.
     * @return `*this`, for chaining.
     */
    Response& json(std::string_view body) &
    {
        m_response.set_status(Status::OK);
        m_response.set_header(Token::CONTENT_TYPE, "application/json");
        this->body(body);
        send();
        return *this;
    }

    /**
     * @brief Sends a `302 Found` redirect and flushes the response.
     * @param location the `Location` header value.
     * @return `*this`, for chaining.
     */
    Response& redirect(std::string_view location) &
    {
        m_response.set_status(Status::FOUND);
        m_response.set_header(Token::LOCATION, location);
        send();
        return *this;
    }

    /** @brief Flushes the response to the peer; later calls are no-ops. */
    void send()
    {
        if (m_sent) {
            return;
        }
        m_sent = true;
        m_send();
    }

    /**
     * @brief Whether `send()` has already run.
     * @return true once the response has been flushed.
     */
    [[nodiscard]] bool sent() const noexcept
    {
        return m_sent;
    }

    /**
     * @brief Escape hatch: the underlying protocol response.
     * @return the wrapped response.
     */
    [[nodiscard]] interfaces::io::IResponse& raw() noexcept
    {
        return m_response;
    }

private:
    interfaces::io::IResponse& m_response;
    std::function<void()> m_send;
    bool m_sent{false};
};

} // namespace protify
