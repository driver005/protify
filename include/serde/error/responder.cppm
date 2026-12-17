module;

export module serde:error_responder;

import std;
import interfaces;
import serde_types;
import serde_core;
import :facade;

export namespace error {

/** @brief Writes `AppError` payloads through HTTP response abstractions. */
class ErrorResponder
{
public:
    /** @brief Binds the responder to the serde service used for error payloads. */
    explicit ErrorResponder(const serde::Serde& service) noexcept :
        m_serde(service)
    {
    }

    /** @brief Sends `error` as a response and invokes `send`. */
    void send(
        const AppError& error,
        interfaces::io::IResponse& res,
        std::function<void()> send
    ) const
    {
        res.set_status(error.get_status());
        res.set_body(m_serde.serialize(serde::json_content_type, error));
        send();
    }

    /** @brief Sends `error` through a response sink. */
    void send(const AppError& error, interfaces::io::ResponseSink& sink) const
    {
        sink.set_status(error.get_status());
        sink.set_body(m_serde.serialize(serde::json_content_type, error));
        sink.send();
    }

private:
    const serde::Serde& m_serde;
};

} // namespace error
