export module interfaces:database;

import std;
import shared;

export namespace interfaces {

/** @brief Async database backend abstraction used by storage plugins. */
class IDatabase
{
public:
    virtual ~IDatabase() = default;
    IDatabase() = default;
    IDatabase(const IDatabase&) = delete;
    IDatabase& operator=(const IDatabase&) = delete;
    IDatabase(IDatabase&&) = delete;
    IDatabase& operator=(IDatabase&&) = delete;

    /** @brief Name of the concrete backend, e.g. `"postgres"`. */
    [[nodiscard]] virtual std::string_view backend_name() const noexcept = 0;

    /** @brief Whether the backend has a live connection; defaults to true. */
    [[nodiscard]] virtual bool is_connected() const noexcept
    {
        return true;
    }

    /** @brief Runs async DDL/table creation; the result arrives through `result`. */
    virtual void create(std::string_view payload, shared::QueryReadFn&& result) noexcept = 0;

    /** @brief Runs an async query; the result arrives through `result`. */
    virtual void query(std::string_view payload, shared::QueryReadFn&& result) noexcept = 0;

    /** @brief Runs an async insert; the result arrives through `result`. */
    virtual void insert(std::string_view payload, shared::QueryReadFn&& result) noexcept = 0;

    /** @brief Runs an async update; the result arrives through `result`. */
    virtual void update(std::string_view payload, shared::QueryReadFn&& result) noexcept = 0;

    /** @brief Runs an async delete; the result arrives through `result`. */
    virtual void remove(std::string_view payload, shared::QueryReadFn&& result) noexcept = 0;
};

} // namespace interfaces
