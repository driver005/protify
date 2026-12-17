module;

#include <openssl/ssl.h>

export module io_base_engine:sonic_ssl_callback;

import std;
import telemetry;

export class SslTelemetryCallback
{
public:
    [[nodiscard]] int ex_data_index() const
    {
        static const int INDEX =
            SSL_CTX_get_ex_new_index(0, nullptr, nullptr, nullptr, nullptr);
        return INDEX;
    }

    void install(SSL_CTX* ctx, telemetry::TelemetryRef* telemetry_ref) const
    {
        SSL_CTX_set_ex_data(ctx, ex_data_index(), telemetry_ref);
        SSL_CTX_set_info_callback(ctx, &SslTelemetryCallback::c_callback);
    }

    void operator()(const SSL* ssl, int where, int ret) const
    {
        if ((where & SSL_CB_ALERT) == 0) {
            return;
        }

        SSL_CTX* ctx = SSL_get_SSL_CTX(ssl);
        auto* telemetry_ref = ctx != nullptr
            ? static_cast<telemetry::TelemetryRef*>(SSL_CTX_get_ex_data(ctx, ex_data_index()))
            : nullptr;
        telemetry::TelemetryRef telemetry;
        if (telemetry_ref != nullptr) {
            telemetry = *telemetry_ref;
        }

        const char* type = (where & SSL_CB_READ) ? "read" : "write";
        telemetry.warning(
            "SocketLib",
            "SSL alert [{}] on socket {}: {} - {}",
            type,
            reinterpret_cast<const void*>(ssl),
            SSL_alert_type_string_long(ret),
            SSL_alert_desc_string_long(ret)
        );
        telemetry.event(
            "socket.tls.alert",
            {{"direction", type},
             {"alert_type", SSL_alert_type_string_long(ret)},
             {"alert_desc", SSL_alert_desc_string_long(ret)}}
        );
    }

private:
    static void c_callback(const SSL* ssl, int where, int ret)
    {
        SslTelemetryCallback{}(ssl, where, ret);
    }
};
