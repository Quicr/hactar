#ifndef __MOQ_CHANNEL__
#define __MOQ_CHANNEL__

#include "logger.hh"
#include "moq_object_cache.hh"
#include "serial.hh"
#include "ui_moq_messages.hh"
#if HACTAR_LEGACY_LIBQUICR
#include <quicr/publish_track_handler.h>
#include <quicr/subscribe_track_handler.h>
#else
#include <quicr/handlers/publish_track_handler.h>
#include <quicr/handlers/subscribe_track_handler.h>
#endif
#include <atomic>
#include <cstdint>
#include <deque>
#include <exception>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace moq
{

// The subscription for a channel that UI set up with MoqSetupChannel. Tells UI about each change
// of its state with MoqChannelStatus. Puts the objects from the relay in the cache, and tells UI
// about each one with MoqGotObject.
class Channel : public quicr::SubscribeTrackHandler
{
#if HACTAR_LEGACY_LIBQUICR
    using ErrorCode = quicr::messages::ErrorCode;
#else
    using ErrorCode = quicr::ErrorCode;
#endif

public:
    Channel(const quicr::FullTrackName& full_track_name,
            uint16_t channel_id,
            Serial& ui_layer,
            ObjectCache& object_cache);

    // Sends the current state to UI, even if it did not change.
    void ReportState();

    bool HasFailed() const;

    // Returns false if this is already subscribed on the current connection to the relay.
    bool BeginSubscribe();

    // The subscribe could not be sent, or the relay rejected it.
    void SubscribeFailed(const char* reason);

    // Stops sending anything to UI, for when another object takes over the channel.
    void Detach();

    //
    // overrides from SubscribeTrackHandler, called by the threads of libquicr
    //
    void StatusChanged(Status status) override;
    // The default for this does nothing, not even change the status.
    void RequestError(ErrorCode error_code, std::string reason) override;
    void ObjectReceived(
        const quicr::ObjectHeaders& headers,
        quicr::BytesSpan data,
        std::optional<quicr::messages::StreamHeaderProperties> stream_mode = std::nullopt) override;

private:
    // These need the mutex to be locked
    void SetState(ui_moq::ChannelState new_state);
    void SendState();

    const uint16_t channel_id;
    Serial& ui_layer;
    ObjectCache& object_cache;

    // Held while sending, so that UI gets the messages in the order that things happened.
    mutable std::mutex mutex;
    ui_moq::ChannelState state;
    bool subscribed;
    bool detached;
};

// Publishes the objects from UI on the track of a channel, with the ids that UI gave them. This is
// only for one connection to the relay, after that use Renew.
class ChannelWriter : public quicr::PublishTrackHandler
{
#if HACTAR_LEGACY_LIBQUICR
    using ErrorCode = quicr::messages::ErrorCode;
#else
    using ErrorCode = quicr::ErrorCode;
#endif

public:
    ChannelWriter(const quicr::FullTrackName& full_track_name,
                  uint16_t channel_id,
                  quicr::messages::Location largest_location = {0, 0});

    // Sends the object, now or when the relay has accepted the track.
    void Push(uint64_t group_id, uint64_t object_id, std::span<const uint8_t> payload);

    // Returns false if this was already published.
    bool BeginPublish();

    // This can not send anything any more.
    void End();
    bool HasEnded() const;

    // Makes the one to use after this has ended. It gets the objects that were not sent yet.
    std::shared_ptr<ChannelWriter> Renew();

    //
    // overrides from PublishTrackHandler, called by the threads of libquicr
    //
    void StatusChanged(Status status) override;
    void RequestError(ErrorCode error_code, std::string reason) override;

private:
    struct Object
    {
        quicr::messages::Location id;
        std::vector<uint8_t> payload;
    };

    static constexpr size_t Max_Waiting = 10;

    void SendWaiting();
    // This needs the mutex to be locked
    void Send(const Object& object);

    const uint16_t channel_id;

    // libquicr can call StatusChanged with its own locks held, so only lock this there when the
    // track can be used.
    std::mutex mutex;
    std::deque<Object> waiting;
    std::optional<quicr::messages::Location> last_sent;
    std::atomic<bool> published;
    std::atomic<bool> ended;
};

// The tracks of a channel. There is no writer until UI publishes something on the channel, as it
// can also be the track of another device.
struct ChannelTracks
{
    std::shared_ptr<Channel> reader;
    std::shared_ptr<ChannelWriter> writer;
};

// Publishes the track of the channel, if there is something to publish and unless that was
// already done.
template <typename Session>
void PublishChannel(Session& session, ChannelTracks& tracks)
{
    if (!tracks.writer)
    {
        return;
    }
    if (tracks.writer->HasEnded())
    {
        tracks.writer = tracks.writer->Renew();
    }
    if (!tracks.writer->BeginPublish())
    {
        return;
    }

    try
    {
        session.PublishTrack(tracks.writer);
    }
    catch (const std::exception& ex)
    {
        NET_LOG_ERROR("Channel publish failed: %.100s", ex.what());
        tracks.writer->End();
    }
}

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

// Starts using the channel on a session that is ready. This publishes first, as a relay can reject
// a subscribe for a track without a publisher.
template <typename Session>
void ConnectChannel(Session& session, ChannelTracks& tracks)
{
    PublishChannel(session, tracks);
    SubscribeChannel(session, tracks.reader);
}

} // namespace moq

#endif
