import std;
import error;
import interfaces;
import mock_json_format;
import serde;

int main()
{
    const auto error =
        error::AppErrorBuilder{}.operator()(serde::AppErrorKind::INVALID_JSON, "invalid JSON");
    MockJsonFormat json;
    serde::SerdeRuntime runtime;
    if (!runtime.add(json, {})) {
        return 1;
    }
    serde::Serde service{runtime};
    serde::Store store{service};
    const auto text = store.encode_json(error);
    const auto expected = std::string{R"({"error":"INVALID_JSON","message":"invalid JSON"})"};
    const auto status_ok = error.get_status() == interfaces::io::types::Status::BAD_REQUEST;
    return text == expected && status_ok ? 0 : 1;
}
