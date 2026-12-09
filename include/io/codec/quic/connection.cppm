module;
#include <openssl/quic.h>
#include <openssl/ssl.h>
export module io_quic:connection;

import std;
import :types;
// Per-connection QUIC wrapper around an OpenSSL connection SSL*.
//
// A Connection SSL* is obtained from SSL_accept_connection() on a listener.
// OpenSSL owns: QUIC packet I/O, handshake, ACK, loss recovery, flow control,
// stream multiplexing. We drive it with SSL_handle_events() and read/write
// streams via SSL_accept_stream / SSL_read_ex / SSL_write_ex.
//
// Stream read state machine (SSL_get_stream_read_state):
//   SSL_STREAM_STATE_NONE      — no data yet, don't call SSL_read_ex
//   SSL_STREAM_STATE_OK        — data available
//   SSL_STREAM_STATE_FINISHED  — FIN received, drain remaining data then free
//   SSL_STREAM_STATE_RESET_*   — peer reset, discard and free
//   SSL_STREAM_STATE_CONN_CLOSED — connection gone

namespace quic {

export class Connection
{
public:
    using StreamDataFn =
        std::function<void(std::uint64_t stream_id, std::vector<std::byte> data, bool fin)>;

    /**
     * @brief Wraps a fresh connection `SSL*` and takes ownership.
     * @warning Must come from `SSL_accept_connection()`; the dtor calls `SSL_free` on it.
     * @param conn_ssl connection `SSL*`; ownership transfers here.
     * @param on_stream_data callback fired per stream chunk as it arrives; optional.
     */
    explicit Connection(SSL* conn_ssl, StreamDataFn on_stream_data = {}) :
        m_ssl(conn_ssl),
        m_on_stream_data(std::move(on_stream_data))
    {
    }

    /**
     * @brief Frees every tracked stream `SSL*`, then the connection `SSL*` itself.
     */
    ~Connection()
    {
        // Free every tracked stream first, then the connection itself — streams don't outlive
        // their parent connection SSL*.
        for (auto& [id, ssl]: m_streams) {
            ::SSL_free(ssl);
        }
        if (m_ssl != nullptr) {
            ::SSL_free(m_ssl);
        }
    }

    /** @brief Deleted: `SSL*` ownership can't be shared. */
    Connection(const Connection&) = delete;
    /** @brief Same deal as the copy ctor: `SSL*` ownership can't be shared. */
    Connection& operator=(const Connection&) = delete;

    /**
     * @brief Steals `other`'s `SSL*` and stream state, leaving it null so its dtor no-ops.
     * @param other the connection being moved from; left empty after this runs.
     */
    Connection(Connection&& other) noexcept :
        m_ssl(std::exchange(other.m_ssl, nullptr)),
        m_on_stream_data(std::move(other.m_on_stream_data)),
        m_streams(std::move(other.m_streams)),
        m_state(other.m_state),
        m_handshake_done(other.m_handshake_done)
    {
    }

    /**
     * @brief Frees what this connection holds, then steals `other`'s SSL* and state.
     * @param other the connection being moved from; left empty after this runs.
     * @return `*this`.
     */
    Connection& operator=(Connection&& other) noexcept
    {
        if (this != &other) {
            for (auto& [id, ssl]: m_streams) {
                ::SSL_free(ssl);
            }
            if (m_ssl != nullptr) {
                ::SSL_free(m_ssl);
            }
            m_ssl = std::exchange(other.m_ssl, nullptr);
            m_on_stream_data = std::move(other.m_on_stream_data);
            m_streams = std::move(other.m_streams);
            m_state = other.m_state;
            m_handshake_done = other.m_handshake_done;
        }
        return *this;
    }

    /**
     * @brief Pumps the QUIC engine one tick: events, handshake, then stream polling.
     * @note Call on `SSL_get_event_timeout` or new UDP data; skipping ticks stalls the connection.
     * @warning Any handshake error besides WANT_READ/WANT_WRITE flips to Closed for good.
     */
    void tick()
    {
        // Always drain OpenSSL's internal event queue first, handshake or not.
        ::SSL_handle_events(m_ssl);

        // Still shaking hands — push it forward one step.
        if (!m_handshake_done) {
            const int RC = ::SSL_do_handshake(m_ssl);
            if (RC == 1) {
                m_handshake_done = true;
                m_state = ConnState::Connected;
                // Fire once — lets the application open server-initiated streams
                // (e.g. H3 control stream) before poll_streams runs.
                if (m_on_connected) {
                    m_on_connected();
                }
            } else {
                // Anything other than WANT_READ/WANT_WRITE is a hard failure — no retry,
                // straight to Closed.
                const int ERR = ::SSL_get_error(m_ssl, RC);
                if (ERR != SSL_ERROR_WANT_READ && ERR != SSL_ERROR_WANT_WRITE) {
                    m_state = ConnState::Closed;
                }
            }
        }

        // Once connected, pull whatever's available off every open stream.
        if (m_state == ConnState::Connected) {
            poll_streams();
        }

        // Peer signaled shutdown — reflect that in our own state.
        if ((::SSL_get_shutdown(m_ssl) & SSL_RECEIVED_SHUTDOWN) != 0) {
            m_state = ConnState::Closed;
        }
    }

    /**
     * @brief Opens a persistent server-initiated stream, tracked in `m_streams` across ticks.
     * @note The motion for long-lived streams like the H3 control stream.
     * @param unidirectional true for a uni stream, false (default) for bidi.
     * @return the QUIC stream id, or `UINT64_MAX` if not Connected or the open failed.
     */
    std::uint64_t open_stream(bool unidirectional = false)
    {
        // Can't open streams before the handshake's landed.
        if (m_state != ConnState::Connected) {
            return UINT64_MAX;
        }
        SSL* stream_ssl = ::SSL_new_stream(m_ssl, unidirectional ? SSL_STREAM_FLAG_UNI : 0);
        if (stream_ssl == nullptr) {
            return UINT64_MAX;
        }
        // Stash it under its stream id so it stays alive across ticks.
        const std::uint64_t ID = ::SSL_get_stream_id(stream_ssl);
        m_streams[ID] = stream_ssl;
        return ID;
    }

    /**
     * @brief Opens a stream, writes `data`, and by default FINs and frees it.
     * @warning No partial-write recovery: the return says whether every byte landed.
     * @param data the bytes to write to the new stream.
     * @param fin true (default) closes the stream after writing; false keeps it in `m_streams`.
     * @param unidirectional true for a uni stream, false (default) for bidi.
     * @return true if Connected, stream creation succeeded, and all of `data` got written.
     */
    bool send_stream(std::span<const std::byte> data, bool fin = true, bool unidirectional = false)
    {
        // Same connected-state and stream-creation guards as open_stream().
        if (m_state != ConnState::Connected) {
            return false;
        }
        SSL* stream_ssl = ::SSL_new_stream(m_ssl, unidirectional ? SSL_STREAM_FLAG_UNI : 0);
        if (stream_ssl == nullptr) {
            return false;
        }

        std::size_t written = 0;
        ::SSL_write_ex(stream_ssl, data.data(), data.size(), &written);

        // Default motion is FIN-and-free; opting out keeps it alive for further write_stream()
        // calls under its stream id.
        if (fin) {
            ::SSL_shutdown(stream_ssl);
            ::SSL_free(stream_ssl);
        } else {
            m_streams[::SSL_get_stream_id(stream_ssl)] = stream_ssl;
        }
        return written == data.size();
    }

    /**
     * @brief Writes to an already-open stream by id, optionally FIN-ing and freeing it.
     * @note An unknown id just returns false; no throw.
     * @param stream_id id of a stream tracked in `m_streams`.
     * @param data the bytes to write.
     * @param fin true shuts the stream down and erases it after this write.
     * @return true if `stream_id` was found and all of `data` got written.
     */
    bool write_stream(std::uint64_t stream_id, std::span<const std::byte> data, bool fin = false)
    {
        // Unknown id is a plain L, no throw — just report failure.
        auto it = m_streams.find(stream_id);
        if (it == m_streams.end()) {
            return false;
        }

        std::size_t written = 0;
        ::SSL_write_ex(it->second, data.data(), data.size(), &written);

        // Caller wants this write to be the last one — shut it down and drop our tracking.
        if (fin) {
            ::SSL_shutdown(it->second);
            ::SSL_free(it->second);
            m_streams.erase(it);
        }
        return written == data.size();
    }

    /**
     * @brief Wires the callback fired once, right when the handshake completes.
     * @note The hook for opening server-initiated streams before peer data shows up.
     * @param callback run on connect; replaces any previous one.
     */
    void on_connected(std::function<void()> callback)
    {
        m_on_connected = std::move(callback);
    }

    /**
     * @brief Sets or replaces the per-stream data callback after construction.
     * @param callback the callback to run for each chunk of stream data.
     */
    void on_stream(StreamDataFn callback)
    {
        m_on_stream_data = std::move(callback);
    }

    /**
     * @brief The raw `SSL*`, for `quic::Server` to schedule `SSL_get_event_timeout`.
     * @warning No lifetime guarantee beyond this Connection; don't stash it, don't free it.
     * @return the connection's native `SSL*` handle.
     */
    [[nodiscard]] SSL* native() const noexcept
    {
        return m_ssl;
    }

    /**
     * @brief Where this connection sits in the handshake/closing lifecycle.
     * @return the current ConnState.
     */
    [[nodiscard]] ConnState state() const noexcept
    {
        return m_state;
    }

    /**
     * @brief Whether the handshake finished and the connection is live.
     * @return true if state is Connected.
     */
    [[nodiscard]] bool connected() const noexcept
    {
        return m_state == ConnState::Connected;
    }

private:
    /**
     * @brief Accepts new streams, then drains every tracked stream and fires the data callback.
     * @note NONE is skipped; RESET states are discarded; OK and FINISHED are drained.
     * @warning The scratch buffer doubles on full reads, so exact-fit chunks grow it unbounded.
     */
    void poll_streams()
    {
        // Drain the accept queue — non-blocking.
        SSL* incoming = nullptr;
        while ((incoming = ::SSL_accept_stream(m_ssl, SSL_ACCEPT_STREAM_NO_BLOCK)) != nullptr) {
            m_streams[::SSL_get_stream_id(incoming)] = incoming;
        }

        for (auto it = m_streams.begin(); it != m_streams.end();) {
            SSL* stream_ssl = it->second;
            const int RS = ::SSL_get_stream_read_state(stream_ssl);

            // Skip streams with nothing to read yet.
            if (RS == SSL_STREAM_STATE_NONE) {
                ++it;
                continue;
            }

            // Discard reset streams immediately.
            if (RS == SSL_STREAM_STATE_RESET_REMOTE || RS == SSL_STREAM_STATE_RESET_LOCAL ||
                RS == SSL_STREAM_STATE_CONN_CLOSED) {
                ::SSL_free(stream_ssl);
                it = m_streams.erase(it);
                continue;
            }

            // SSL_STREAM_STATE_OK or SSL_STREAM_STATE_FINISHED — read all data.
            std::vector<std::byte> buf(65'536);
            std::size_t total = 0;
            for (;;) {
                std::size_t read_count = 0;
                if (::SSL_read_ex(
                        stream_ssl,
                        buf.data() + total,
                        buf.size() - total,
                        &read_count
                    ) != 1) {
                    break;
                }
                total += read_count;
                if (total == buf.size()) {
                    buf.resize(buf.size() * 2);
                }
            }

            // Re-check read state after the drain loop too — FIN can show up mid-read, not just
            // as the state we walked in with.
            const bool FIN = (RS == SSL_STREAM_STATE_FINISHED) ||
                             (::SSL_get_stream_read_state(stream_ssl) == SSL_STREAM_STATE_FINISHED);

            // Only fire the callback if something actually got read.
            if (total > 0) {
                buf.resize(total);
                if (m_on_stream_data) {
                    m_on_stream_data(it->first, std::move(buf), FIN);
                }
            }

            // FIN means this stream's done — free it and drop it from tracking; otherwise move
            // on to the next stream, this one stays open.
            if (FIN) {
                ::SSL_free(stream_ssl);
                it = m_streams.erase(it);
            } else {
                ++it;
            }
        }
    }

    SSL* m_ssl{nullptr};
    std::function<void()> m_on_connected;
    StreamDataFn m_on_stream_data;
    std::unordered_map<std::uint64_t, SSL*> m_streams;
    ConnState m_state{ConnState::Handshaking};
    bool m_handshake_done{false};
};

} // namespace quic

// Connection's contract requires a real SSL* from SSL_accept_connection() — every method that
// actually touches m_ssl (tick(), poll_streams(), a stream open/write that gets past the
// Connected-state guard) needs a live QUIC handshake, not reproducible here. What IS safe to
// exercise: the state-machine surface that early-returns before ever touching m_ssl when the
// connection isn't Connected yet — true for a freshly-constructed Connection regardless of what
// SSL* it wraps, and its destructor's SSL_free(nullptr) is a documented no-op, so a null SSL*
// is safe to construct with as long as tick()/poll_streams() are never called on it.
