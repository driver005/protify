import std;
import error;
import serde;
import interfaces;

int main()
{
    const auto error =
        error::AppErrorBuilder{}.operator()(error::AppErrorKind::INVALID_JSON, "invalid JSON");
    serde::Store store;
    const auto text = store.encode_json(error);
    const auto expected = std::string{R"({"error":"INVALID_JSON","message":"invalid JSON"})"};
    const auto status_ok = error.get_status() == interfaces::io::types::Status::BAD_REQUEST;
    return text == expected && status_ok ? 0 : 1;
}
