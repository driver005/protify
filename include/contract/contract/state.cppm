module;

#include <format>
#include <utility>

export module contract:contract_state;

import std;

export namespace contract {

enum class ContractState : std::uint8_t
{
    IDLE = 0x00'00'00'00ULL,      // No flags set - initial/unscheduled state
    SCHEDULED = 0x00'00'00'01ULL, // schedule_flag
    EXECUTING = 0x00'00'00'02ULL, // execute_flag
    RELEASED = 0x00'00'00'04ULL,  // release_flag
};

constexpr ContractState operator~(ContractState state)
{
    return static_cast<ContractState>(~std::to_underlying(state));
}

constexpr ContractState operator|(ContractState first_state, ContractState second_state)
{
    return static_cast<ContractState>(
        std::to_underlying(first_state) | std::to_underlying(second_state)
    );
}

constexpr ContractState operator&(ContractState first_state, ContractState second_state)
{
    return static_cast<ContractState>(
        std::to_underlying(first_state) & std::to_underlying(second_state)
    );
}

} // namespace contract

export template<>
class std::formatter<contract::ContractState>
{
public:
    /**
     * @brief Parses the format spec; this one has none and accepts anything.
     * @param ctx the parse context.
     * @return iterator at the parse context's begin, unchanged.
     */
    static constexpr auto parse(std::format_parse_context& ctx)
    {
        return ctx.begin();
    }

    /**
     * @brief Formats a ContractState as pipe-joined flag names, or `IDLE` for zero.
     * @tparam FormatContext the format context type, deduced from `ctx`.
     * @param state the state to format.
     * @param ctx the format context to write into.
     * @return iterator past the written output.
     */
    template<typename FormatContext>
    auto format(contract::ContractState state, FormatContext& ctx) const
    {
        using contract::ContractState;

        // IDLE is the zero state — none of the flag checks below would fire, so short-circuit.
        if (state == ContractState::IDLE) {
            return std::format_to(ctx.out(), "IDLE");
        }

        // Otherwise check each flag bit and append its name, pipe-separated.
        std::string result;
        auto val = std::to_underlying(state);
        if (val & std::to_underlying(ContractState::SCHEDULED)) {
            result += "SCHEDULED|";
        }
        if (val & std::to_underlying(ContractState::EXECUTING)) {
            result += "EXECUTING|";
        }
        if (val & std::to_underlying(ContractState::RELEASED)) {
            result += "RELEASED|";
        }
        // Trailing "|" from the last append has to go.
        if (!result.empty()) {
            result.pop_back();
        }

        return std::format_to(ctx.out(), "{}", result);
    }
};


