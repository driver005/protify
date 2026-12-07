export module io_base_engine:types;

import std;

export namespace io::base::engine {

template<typename T>
using IoResult = std::expected<T, std::error_code>;

class IoCompletion
{
    public:
    std::uint64_t user_data{0};
    std::int32_t result{0};
};

} // namespace io::base::engine
