export module hashmap:raw_slot;

import std;

export namespace hashmap::swiss {

template<typename Entry>
class alignas(alignof(Entry)) RawSlot
{
public:
    // Destructor declared first (and defaulted on its only declaration) so the compiler
    // treats this as trivially destructible — it's raw byte storage, nothing to tear down.
    ~RawSlot() = default;
    RawSlot() = default;
    RawSlot(const RawSlot&) = default;
    RawSlot& operator=(const RawSlot&) = default;
    RawSlot(RawSlot&&) = default;
    RawSlot& operator=(RawSlot&&) = default;

private:
    std::byte m_data[sizeof(Entry)];
};

} // namespace hashmap::swiss
