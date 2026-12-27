#ifndef __MOQ_CHANNEL__
#define __MOQ_CHANNEL__

#include "logger.hh"
#include "serial.hh"
#include "ui_moq_messages.hh"
#if HACTAR_LEGACY_LIBQUICR
#include <quicr/subscribe_track_handler.h>
#else
#include <quicr/handlers/subscribe_track_handler.h>
#endif
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <string>

namespace moq
{

// The subscription for a channel that UI set up with MoqSetupChannel. Tells UI about each change
// of its state with MoqChannelStatus.
class Channel : public quicr::SubscribeTrackHandler
{
#if HACTAR_LEGACY_LIBQUICR
    using ErrorCode = quicr::messages::ErrorCode;
#else
    using ErrorCode = quicr::ErrorCode;
#endif

public:
    Channel(const quicr::FullTrackName& full_track_name, uint16_t channel_id, Serial& ui_layer);

    // Sends the current state to UI, even if it did not change.
    void ReportState();

    bool HasFailed() const;

    // Returns false if this is already subscribed on the current connection to the relay.
    bool BeginSubscribe();

    // The subscribe could not be sent, or the relay rejected it.
    void SubscribeFailed(const char* reason);

    // Stops sending the state to UI, for when another object takes over the channel.
    void Detach();

    //
    // overrides from SubscribeTrackHandler, called by the threads of libquicr
    //
    void StatusChanged(Status status) override;
    // The default for this does nothing, not even change the status.
    void RequestError(ErrorCode error_code, std::string reason) override;

private:
    // These need the mutex to be locked
    void SetState(ui_moq::ChannelState new_state);
    void SendState();

    const uint16_t channel_id;
    Serial& ui_layer;

    // Held while sending, so that UI gets the states in the order that they happened.
    mutable std::mutex mutex;
    ui_moq::ChannelState state;
    bool subscribed;
    bool detached;
};

// Subscribes to the track of the channel, unless that was already done.
template <typename Session>
void SubscribeChannel(Session& session, const std::shared_ptr<Channel>& channel)
{
    if (!channel->BeginSubscribe())
    {
        return;
    }

    try
    {
        session.SubscribeTrack(channel);
    }
    catch (const std::exception& ex)
    {
        channel->SubscribeFailed(ex.what());
    }
}

} // namespace moq

#endif
