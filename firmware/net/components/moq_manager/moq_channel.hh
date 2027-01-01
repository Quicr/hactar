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
#include <quicr/attributes.h>
#include <quicr/handlers/publish_track_handler.h>
#include <quicr/handlers/subscribe_namespace_handler.h>
#include <quicr/handlers/subscribe_track_handler.h>
#include <quicr/reply.h>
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

#if !HACTAR_LEGACY_LIBQUICR
namespace quicr
{
class Session;
}
#endif

namespace moq
{

// The subscription for a subscribe channel that UI set up with MoqSetupChannel. Tells UI about each
// change of its state with MoqChannelStatus. Puts the objects from the relay in the cache, and
// tells UI about each one with MoqGotObject.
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

#if !HACTAR_LEGACY_LIBQUICR

// Receives one of the tracks of a subscribe tracks channel. The relay started this with a PUBLISH.
// The objects are handled like the ones of a Channel. This does not tell UI about its state, as the
// channel is still good when one of its tracks ends.
class PushedTrack : public quicr::SubscribeTrackHandler
{
public:
    PushedTrack(const quicr::FullTrackName& full_track_name,
                uint16_t channel_id,
                Serial& ui_layer,
                ObjectCache& object_cache);

    // Stops sending anything to UI.
    void Detach();

    //
    // overrides from SubscribeTrackHandler, called by the threads of libquicr
    //
    void StatusChanged(Status status) override;
    void ObjectReceived(
        const quicr::ObjectHeaders& headers,
        quicr::BytesSpan data,
        std::optional<quicr::messages::StreamHeaderProperties> stream_mode = std::nullopt) override;

private:
    const uint16_t channel_id;
    Serial& ui_layer;
    ObjectCache& object_cache;

    std::mutex mutex;
    bool detached;
};

// The subscription for a subscribe tracks channel. The relay sends a PUBLISH for each track in the
// namespace, now and when there are new ones, and Accept takes those. Tells UI about each change of
// the state of this subscription with MoqChannelStatus. This is only for one subscription, after
// that use Renew.
class TracksChannel : public quicr::SubscribeNamespaceHandler
{
public:
    TracksChannel(const quicr::TrackNamespace& prefix,
                  uint16_t channel_id,
                  Serial& ui_layer,
                  ObjectCache& object_cache);

    // Sends the current state to UI, even if it did not change.
    void ReportState();

    // Returns false if this was already subscribed.
    bool BeginSubscribe();

    // The subscribe could not be sent, or the relay rejected it.
    void SubscribeFailed(const char* reason);

    // This will not get any more tracks.
    bool HasEnded() const;

    // Starts receiving a track that the relay sent a PUBLISH for.
    quicr::Reply<const quicr::PublishResponse, quicr::PublishErrorCode>
    Accept(quicr::Session& session,
           const quicr::RequestInfo& request,
           const quicr::PublishAttributes& attributes);

    // Stops sending anything to UI, for when another object takes over the channel.
    void Detach();

    // Detaches this, and unsubscribes from the namespace and from all of its tracks.
    void Stop(quicr::Session& session);

    // Makes the one to use after this has ended.
    std::shared_ptr<TracksChannel> Renew() const;

    //
    // overrides from SubscribeNamespaceHandler, called by the threads of libquicr
    //
    void StatusChanged(Status status) override;
    void RequestError(quicr::ErrorCode error_code, std::string reason) override;

private:
    void End(ui_moq::ChannelState new_state);
    // These need the mutex to be locked
    void SetState(ui_moq::ChannelState new_state);
    void SendState();

    const uint16_t channel_id;
    Serial& ui_layer;
    ObjectCache& object_cache;

    // Held while sending, so that UI gets the changes in order. Do not call libquicr with this
    // locked, as it calls StatusChanged.
    mutable std::mutex mutex;
    ui_moq::ChannelState state;
    bool subscribed;
    bool ended;
    bool detached;
    // The session owns these for as long as the relay sends the track
    std::vector<std::weak_ptr<PushedTrack>> pushed_tracks;
};

#endif

// Publishes the objects from UI on the track of a publish channel, with the ids that UI gave them.
// Tells UI about each change of its state with MoqChannelStatus. This is only for one connection to
// the relay, after that use Renew.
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
                  Serial& ui_layer,
                  quicr::messages::Location largest_location = {0, 0});

    // Sends the current state to UI, even if it did not change.
    void ReportState();

    // Sends the object, now or when the relay has accepted the track.
    void Push(uint64_t group_id, uint64_t object_id, std::span<const uint8_t> payload);

    // Returns false if this was already published.
    bool BeginPublish();

    // The publish could not be sent, or the relay rejected it.
    void PublishFailed(const char* reason);

    // This can not send anything any more.
    void End();
    bool HasEnded() const;

    // Stops sending anything to UI, for when another object takes over the channel.
    void Detach();

    // Makes the one to use after this has ended, and detaches this. The new one gets the objects
    // that were not sent yet.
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

    void SetState(ui_moq::ChannelState new_state);
    // This needs the state_mutex to be locked
    void SendState();

    const uint16_t channel_id;
    Serial& ui_layer;

    // libquicr can call StatusChanged with its own locks held, so only lock this there when the
    // track can be used.
    std::mutex mutex;
    std::deque<Object> waiting;
    std::optional<quicr::messages::Location> last_sent;
    std::atomic<bool> published;
    std::atomic<bool> ended;

    // Held while sending the state, so that UI gets the changes in order. This is not the mutex
    // above, as StatusChanged can not always lock that. Do not call libquicr with this locked.
    std::mutex state_mutex;
    ui_moq::ChannelState state;
    bool detached;
};

// A channel that UI set up. A publish channel only has a writer, a subscribe channel only has a
// reader, and a subscribe tracks channel only has a tracks_reader.
struct ChannelTracks
{
    ui_moq::ChannelType type = ui_moq::ChannelType::Subscribe;
    quicr::FullTrackName full_track_name;
    std::shared_ptr<Channel> reader;
    std::shared_ptr<ChannelWriter> writer;
#if !HACTAR_LEGACY_LIBQUICR
    std::shared_ptr<TracksChannel> tracks_reader;
#endif
};

// Publishes the track of a publish channel, unless that was already done.
template <typename Session>
void PublishChannel(Session& session, ChannelTracks& tracks)
{
    if (tracks.writer->HasEnded())
    {
        tracks.writer = tracks.writer->Renew();
        tracks.writer->ReportState();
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
        tracks.writer->PublishFailed(ex.what());
    }
}

// Subscribes to the track of a subscribe channel, unless that was already done.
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

#if !HACTAR_LEGACY_LIBQUICR
// Subscribes to the tracks of a subscribe tracks channel, unless that was already done.
template <typename Session>
void SubscribeChannelTracks(Session& session, ChannelTracks& tracks)
{
    if (tracks.tracks_reader->HasEnded())
    {
        // Some of its tracks can still be there, and the relay sends those again for the new one
        tracks.tracks_reader->Stop(session);
        tracks.tracks_reader = tracks.tracks_reader->Renew();
        tracks.tracks_reader->ReportState();
    }
    if (!tracks.tracks_reader->BeginSubscribe())
    {
        return;
    }

    try
    {
        session.SubscribeNamespace(tracks.tracks_reader);
    }
    catch (const std::exception& ex)
    {
        tracks.tracks_reader->SubscribeFailed(ex.what());
    }
}
#endif

// Starts using the channel on a session that is ready.
template <typename Session>
void ConnectChannel(Session& session, ChannelTracks& tracks)
{
    if (tracks.writer)
    {
        PublishChannel(session, tracks);
    }
    if (tracks.reader)
    {
        SubscribeChannel(session, tracks.reader);
    }
#if !HACTAR_LEGACY_LIBQUICR
    if (tracks.tracks_reader)
    {
        SubscribeChannelTracks(session, tracks);
    }
#endif
}

} // namespace moq

#endif
