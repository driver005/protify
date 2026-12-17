module;

#include <cerrno>
#include <linux/time_types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>

export module io_base_leverage:posix_pending_op;

import std;
import :types;

export namespace io::base::leverage {

// Pending operation structure
class PendingOp
{
public:
    void set_callback(completion_callback callback)
    {
        m_callback = std::move(callback);
    }

    void set_buffer(void* buffer)
    {
        m_buffer = buffer;
    }

    void set_buffer_size(unsigned buffer_size)
    {
        m_buffer_size = buffer_size;
    }

    void set_offset(off_t offset)
    {
        m_offset = offset;
    }

    void set_op_type(int op_type)
    {
        m_op_type = op_type;
    }

    [[nodiscard]] completion_callback& get_callback()
    {
        return m_callback;
    }

    [[nodiscard]] void* get_buffer() const
    {
        return m_buffer;
    }

    [[nodiscard]] unsigned get_buffer_size() const
    {
        return m_buffer_size;
    }

    [[nodiscard]] off_t get_offset() const
    {
        return m_offset;
    }

    [[nodiscard]] int get_op_type() const
    {
        return m_op_type;
    }

private:
    completion_callback m_callback;
    void* m_buffer = nullptr;
    unsigned m_buffer_size = 0;
    off_t m_offset = 0;
    int m_op_type = 0;
};

} // namespace io::base::leverage
