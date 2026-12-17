module;
// TODO: Remove if std module is fixed i can not switch to libc++ for now so this is really killing
// me
#include <ranges>

export module io_layer_http2:connection_level_helper;

import std;
import io_types;
import error;
import io_base_compressions;
import telemetry;
import interfaces;
import io_buffering;
import :extension;
import :settings;
import :frame;
import :helper;
import :consts;
import :request;
import :response;



export namespace io::layer::http2 {

class ConnectionLevelHelper
{
public:
    /**
     * @brief Builds the connection-level helper state, tracking the GOAWAY error code to report.
     * @param connection_error_code the error code to report on GOAWAY; defaults to a clean one.
     */
    ConnectionLevelHelper(
        error::http::Http2ErrorCode connection_error_code =
            error::http::Http2ErrorCode::NO_ERROR_CODE
    ) :
        m_connection_error_code{connection_error_code}
    {
    }

    /**
     * @brief Sets the error code to report if this connection sends GOAWAY.
     * @param error_code the error code to store.
     */
    void set_connection_error_code(error::http::Http2ErrorCode error_code) noexcept
    {
        m_connection_error_code = error_code;
    }

    /**
     * @brief The currently tracked connection error code.
     * @return the error code that will be reported on GOAWAY.
     */
    [[nodiscard]] const error::http::Http2ErrorCode& get_connection_error_code() const noexcept
    {
        return m_connection_error_code;
    }

private:
    error::http::Http2ErrorCode m_connection_error_code;
};

} // namespace io::layer::http2
