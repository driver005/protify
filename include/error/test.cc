#include <congelado/c_plugin.h>

import std;
import error;
import interfaces;
import mock_json_format;
import plugin_register;
import serde;

int main()
{
    const auto error =
        error::AppErrorBuilder{}.operator()(serde::AppErrorKind::INVALID_JSON, "invalid JSON");
    MockJsonFormat json;
    plugin::PluginRegister::instance().set_interface("mock-json", CONGELADO_CAP_SERDE, &json);

    serde::Store store;
    const auto text = store.encode_json(error);
    plugin::PluginRegister::instance().clear();
    const auto expected = std::string{R"({"error":"INVALID_JSON","message":"invalid JSON"})"};
    const auto status_ok = error.get_status() == interfaces::io::types::Status::BAD_REQUEST;
    return text == expected && status_ok ? 0 : 1;
}
