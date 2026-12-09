#include <congelado/c_plugin.h>
#include <gtest/gtest.h>
#include <rfl/json.hpp>

import std;
import interfaces;
import io_layer_http2;
import plugin_register;
import serde;

namespace serde::test_support {

// Minimal ISerdeFormat fixture — real JSON round-trip via rfl::json, no plugin machinery.
class MockJsonFormat final : public interfaces::ISerdeFormat
{
public:
    [[nodiscard]] std::string_view content_type() const noexcept override
    {
        return "application/json";
    }

    [[nodiscard]] std::string_view format_name() const noexcept override
    {
        return "mock-json";
    }

    [[nodiscard]] std::expected<std::string, std::string>
    encode(const rfl::Generic& value) const override
    {
        return rfl::json::write(value);
    }

    [[nodiscard]] std::expected<rfl::Generic, std::string>
    decode(std::string_view data) const override
    {
        auto result = rfl::json::read<rfl::Generic>(data);
        if (!result) {
            return std::unexpected{result.error().what()};
        }
        return *result;
    }
};

} // namespace serde::test_support

TEST(ContentNegotiationMiddleware, RejectsUnregisteredContentTypeAs415)
{
    plugin::PluginRegister::instance().clear();

    io::layer::http2::HttpRequest req{1};
    io::layer::http2::HttpResponse res{1};
    req.set_header("content-type", "application/json");
    std::vector<std::byte> body{std::byte{1}};
    req.set_body(std::move(body));

    bool next_called = false;
    bool send_called = false;
    serde::content_negotiation_middleware(
        req,
        res,
        [&](interfaces::io::IRequest&, interfaces::io::IResponse&, std::function<void()>) noexcept
        {
            next_called = true;
        },
        [&]
        {
            send_called = true;
        }
    );

    EXPECT_FALSE(next_called);
    EXPECT_TRUE(send_called);
    EXPECT_EQ(res.get_status(), interfaces::io::types::Status::UNSUPPORTED_MEDIA_TYPE);
}

TEST(ContentNegotiationMiddleware, RejectsUnregisteredAcceptAs406)
{
    plugin::PluginRegister::instance().clear();
    serde::test_support::MockJsonFormat format;
    plugin::PluginRegister::instance().set_interface("mock-json", CONGELADO_CAP_SERDE, &format);

    io::layer::http2::HttpRequest req{1};
    io::layer::http2::HttpResponse res{1};
    req.set_header("accept", "application/toml");

    bool next_called = false;
    bool send_called = false;
    serde::content_negotiation_middleware(
        req,
        res,
        [&](interfaces::io::IRequest&, interfaces::io::IResponse&, std::function<void()>) noexcept
        {
            next_called = true;
        },
        [&]
        {
            send_called = true;
        }
    );

    EXPECT_FALSE(next_called);
    EXPECT_TRUE(send_called);
    EXPECT_EQ(res.get_status(), interfaces::io::types::Status::NOT_ACCEPTABLE);

    plugin::PluginRegister::instance().clear();
}

TEST(ContentNegotiationMiddleware, CallsNextWhenBodylessRequestHasRegisteredAccept)
{
    plugin::PluginRegister::instance().clear();
    serde::test_support::MockJsonFormat format;
    plugin::PluginRegister::instance().set_interface("mock-json", CONGELADO_CAP_SERDE, &format);

    io::layer::http2::HttpRequest req{1};
    io::layer::http2::HttpResponse res{1};
    req.set_header("accept", "application/json");

    bool next_called = false;
    serde::content_negotiation_middleware(
        req,
        res,
        [&](interfaces::io::IRequest&, interfaces::io::IResponse&, std::function<void()>) noexcept
        {
            next_called = true;
        },
        [] {}
    );

    EXPECT_TRUE(next_called);

    plugin::PluginRegister::instance().clear();
}
