export module contract:contract_registry;

import std;
import :contract_handle;
import :contract_group;

export namespace contract {

/**
 * @brief Registry for every `Contract<>` a controller creates.
 * @note Keeps handles in one place so teardown can release them in bulk.
 */
class ContractRegistry
{
public:
    /**
     * @brief Stores a contract handle; the deque keeps handles stable as the registry grows.
     * @param contract the handle to keep alive.
     */
    void add(Contract<> contract)
    {
        m_contracts.push_back(std::move(contract));
    }

    /// @brief Releases every stored contract and clears the registry. Idempotent.
    void release_all() noexcept
    {
        for (auto& contract: m_contracts) {
            contract.release();
        }
        m_contracts.clear();
    }

    /// @brief Number of currently stored contracts.
    [[nodiscard]] std::size_t size() const noexcept
    {
        return m_contracts.size();
    }

    /// @brief True if no contracts are currently stored.
    [[nodiscard]] bool empty() const noexcept
    {
        return m_contracts.empty();
    }

private:
    std::deque<Contract<>> m_contracts;
};

} // namespace contract
