export module interfaces:client;

import std;
import shared;
import :io;

export namespace interfaces {

class IClient
{
public:
    /**
     * @brief Defaulted virtual dtor: polymorphic cleanup works through a base pointer.
     */
    virtual ~IClient() = default;

    // Disallow copying to ensure clean polymorphic handling
    /**
     * @brief Deleted: copying a polymorphic client slices it in half.
     */
    IClient(const IClient&) = delete;
    /**
     * @brief Deleted for the same slicing reason.
     */
    IClient& operator=(const IClient&) = delete;

    /**
     * @brief Defaulted move: ownership may travel, copies may not.
     */
    IClient(IClient&&) noexcept = default;
    /**
     * @brief Defaulted move assignment, matching the move ctor.
     */
    IClient& operator=(IClient&&) noexcept = default;

    /**
     * @brief Called once the connection is up: wires up send/close, returns the read hook.
     * @param send invoked to push bytes onto the wire.
     * @param close invoked to tear the connection down.
     * @return callback to invoke for every inbound read on this connection.
     */
    virtual shared::ReadCallback
    on_connect(shared::SendCallback send, shared::CloseCallback close) = 0;

    /**
     * @brief Ships `request` over this client's connection; that is the whole job.
     * @param request the request to send; serialization is the implementer's problem.
     * @return the stream id the transport assigned, the key for the eventual response.
     */
    virtual std::uint32_t send(io::IRequest& request) = 0;

    /**
     * @brief Builds this client's concrete request type tagged with `stream_id`.
     * @note Base `IRequest` virtuals abort, so this avoids a cast to the concrete type.
     * @param stream_id the stream id to tag the new request with.
     * @return heap-allocated request of this client's concrete protocol type.
     */
    [[nodiscard]] virtual std::unique_ptr<io::IRequest> create_request(std::uint32_t stream_id) = 0;

protected:
    /**
     * @brief Protected: this base is only ever built through a concrete subclass.
     */
    IClient() = default;
};

} // namespace interfaces
