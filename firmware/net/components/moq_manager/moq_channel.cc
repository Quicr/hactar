#include "moq_channel.hh"
#include "ui_net_link.hh"
#if !HACTAR_LEGACY_LIBQUICR
#include <quicr/session.h>
#endif
#include <utility>

using namespace moq;

// Whether UI can get this object, which depends on its size.
static bool CanDeliver(const uint16_t channel_id,
                       const quicr::ObjectHeaders& headers,
                       const quicr::BytesSpan data,
                       const ObjectCache& object_cache)
{
    if (headers.status != quicr::ObjectStatus::kAvailable)
    {
        // This only marks the end of something, and has no payload
        return false;
    }

    if (data.size() > ui_moq::Max_Payload_Size || !object_cache.Fits(headers, data))
    {
        NET_LOG_ERROR("Channel %d dropped group %llu object %llu, too large, payload length %d",
                      (int)channel_id, (unsigned long long)headers.group_id,
                      (unsigned long long)headers.object_id, (int)data.size());
        return false;
    }

    NET_LOG_INFO("Channel %d received group %llu object %llu payload length %d", (int)channel_id,
                 (unsigned long long)headers.group_id, (unsigned long long)headers.object_id,
                 (int)data.size());
    return true;
}

// Puts the object in the cache and tells UI about it. Only for objects that CanDeliver allows.
static void Deliver(const uint16_t channel_id,
                    const quicr::ObjectHeaders& headers,
                    const quicr::BytesSpan data,
                    ObjectCache& object_cache,
                    Serial& ui_layer)
{
    // UI can ask for it as soon as it gets the message, so it has to be in the cache first
    object_cache.Put(channel_id, headers, data);
    ui_layer.Reply(static_cast<uint16_t>(ui_net_link::NetToUi::MoqGotObject),
                   ui_moq::EncodeGotObject({channel_id, headers.group_id, headers.object_id}));
}

Channel::Channel(const quicr::FullTrackName& full_track_name,
                 const uint16_t channel_id,
                 Serial& ui_layer,
                 ObjectCache& object_cache) :
    SubscribeTrackHandler(full_track_name, 3, quicr::messages::GroupOrder::kAscending),
    channel_id(channel_id),
    ui_layer(ui_layer),
    object_cache(object_cache),
    state(ui_moq::ChannelState::Pending),
    subscribed(false),
    detached(false)
{
}

void Channel::ReportState()
{
    std::lock_guard lock(mutex);
    SendState();
}

bool Channel::HasFailed() const
{
    std::lock_guard lock(mutex);
    return state == ui_moq::ChannelState::Error;
}

bool Channel::BeginSubscribe()
{
    std::lock_guard lock(mutex);
    if (subscribed)
    {
        return false;
    }
    subscribed = true;
    return true;
}

void Channel::SubscribeFailed(const char* reason)
{
    NET_LOG_ERROR("Channel %d subscribe failed: %.100s", (int)channel_id, reason);
    std::lock_guard lock(mutex);
    SetState(ui_moq::ChannelState::Error);
}

void Channel::Detach()
{
    std::lock_guard lock(mutex);
    detached = true;
}

void Channel::StatusChanged(const Status status)
{
    NET_LOG_INFO("Channel %d subscribe status %d", (int)channel_id, (int)status);

    std::lock_guard lock(mutex);
    switch (status)
    {
    case Status::kOk:
    case Status::kPaused:
    case Status::kNewGroupRequested:
        SetState(ui_moq::ChannelState::Ready);
        break;
    case Status::kPendingResponse:
        SetState(ui_moq::ChannelState::Pending);
        break;
    case Status::kNotConnected:
        // This is subscribed again when the relay is back
        subscribed = false;
        SetState(ui_moq::ChannelState::Pending);
        break;
    case Status::kError:
    case Status::kNotAuthorized:
    case Status::kNotSubscribed: // the relay ended the subscription, as Detach is used if NET did
    case Status::kSendingUnsubscribe:
    case Status::kCancelled:
    case Status::kDoneByFin:
    case Status::kDoneByReset:
        SetState(ui_moq::ChannelState::Error);
        break;
    }
}

void Channel::RequestError(const ErrorCode error_code, const std::string reason)
{
    NET_LOG_ERROR("Channel %d relay sent error %d", (int)channel_id, (int)error_code);
    SubscribeFailed(reason.c_str());
}

void Channel::ObjectReceived(const quicr::ObjectHeaders& headers,
                             const quicr::BytesSpan data,
                             std::optional<quicr::messages::StreamHeaderProperties>)
{
    if (!CanDeliver(channel_id, headers, data, object_cache))
    {
        return;
    }

    std::lock_guard lock(mutex);
    if (!detached)
    {
        Deliver(channel_id, headers, data, object_cache, ui_layer);
    }
}

void Channel::SetState(const ui_moq::ChannelState new_state)
{
    if (state == new_state)
    {
        return;
    }
    state = new_state;
    SendState();
}

void Channel::SendState()
{
    if (detached)
    {
        return;
    }
    ui_layer.Reply(static_cast<uint16_t>(ui_net_link::NetToUi::MoqChannelStatus),
                   ui_moq::EncodeChannelStatus(channel_id, state));
}

#if !HACTAR_LEGACY_LIBQUICR

// libquicr uses the priority of the publisher for these, and ignores this one
static constexpr uint8_t Pushed_Track_Priority = 3;

PushedTrack::PushedTrack(const quicr::FullTrackName& full_track_name,
                         const uint16_t channel_id,
                         Serial& ui_layer,
                         ObjectCache& object_cache) :
    SubscribeTrackHandler(full_track_name,
                          Pushed_Track_Priority,
                          quicr::messages::GroupOrder::kAscending,
                          std::monostate{},
                          std::nullopt,
                          true),
    channel_id(channel_id),
    ui_layer(ui_layer),
    object_cache(object_cache),
    detached(false)
{
}

void PushedTrack::Detach()
{
    std::lock_guard lock(mutex);
    detached = true;
}

void PushedTrack::StatusChanged(const Status status)
{
    NET_LOG_INFO("Channel %d pushed track status %d", (int)channel_id, (int)status);
}

void PushedTrack::ObjectReceived(const quicr::ObjectHeaders& headers,
                                 const quicr::BytesSpan data,
                                 std::optional<quicr::messages::StreamHeaderProperties>)
{
    if (!CanDeliver(channel_id, headers, data, object_cache))
    {
        return;
    }

    std::lock_guard lock(mutex);
    if (!detached)
    {
        Deliver(channel_id, headers, data, object_cache, ui_layer);
    }
}

TracksChannel::TracksChannel(const quicr::TrackNamespace& prefix,
                             const uint16_t channel_id,
                             Serial& ui_layer,
                             ObjectCache& object_cache) :
    SubscribeNamespaceHandler(prefix, Mode::kTracks),
    channel_id(channel_id),
    ui_layer(ui_layer),
    object_cache(object_cache),
    state(ui_moq::ChannelState::Pending),
    subscribed(false),
    ended(false),
    detached(false)
{
}

void TracksChannel::ReportState()
{
    std::lock_guard lock(mutex);
    SendState();
}

bool TracksChannel::BeginSubscribe()
{
    std::lock_guard lock(mutex);
    return !std::exchange(subscribed, true);
}

void TracksChannel::SubscribeFailed(const char* reason)
{
    NET_LOG_ERROR("Channel %d subscribe tracks failed: %.100s", (int)channel_id, reason);
    End(ui_moq::ChannelState::Error);
}

bool TracksChannel::HasEnded() const
{
    std::lock_guard lock(mutex);
    return ended;
}

quicr::Reply<const quicr::PublishResponse, quicr::PublishErrorCode>
TracksChannel::Accept(quicr::Session& session,
                      const quicr::RequestInfo& request,
                      const quicr::PublishAttributes& attributes)
{
    const auto reject = [](const quicr::PublishErrorCode code, const char* reason) {
        return quicr::Unexpected<quicr::Error<quicr::PublishErrorCode>>(code, reason);
    };

    // libquicr also finds this for a track with a namespace that is shorter than the prefix
    const auto& name = attributes.track_full_name;
    const auto order = GetPrefix().IsPrefixOf(name.name_space);
    if (order != std::partial_ordering::less && order != std::partial_ordering::equivalent)
    {
        return reject(quicr::PublishErrorCode::kRejected, "Not in the subscribed namespace");
    }

    const auto track = std::make_shared<PushedTrack>(name, channel_id, ui_layer, object_cache);
    {
        std::lock_guard lock(mutex);
        if (detached || ended)
        {
            return reject(quicr::PublishErrorCode::kRejected, "Not subscribed");
        }
        std::erase_if(pushed_tracks, [](const auto& pushed) { return pushed.expired(); });
        pushed_tracks.push_back(track);
    }

    static constexpr size_t Max_Track_Text = 192;
    static_assert(Max_Track_Text + 48 <= MAX_LOG_LENGTH);
    NET_LOG_INFO("Channel %d got track %s", (int)channel_id,
                 ui_moq::TrackToString({channel_id, ui_moq::ChannelType::SubscribeTracks,
                                        name.name_space.GetEntries(), name.name},
                                       Max_Track_Text)
                     .c_str());

    try
    {
        session.BindSubscriberTrack(request, attributes, track);
    }
    catch (const std::exception& ex)
    {
        NET_LOG_ERROR("Channel %d can not receive track: %.100s", (int)channel_id, ex.what());
        return reject(quicr::PublishErrorCode::kInternalError, "Can not receive track");
    }
    return quicr::PublishResponse{};
}

void TracksChannel::Detach()
{
    std::lock_guard lock(mutex);
    detached = true;
    for (const auto& pushed : pushed_tracks)
    {
        if (const auto track = pushed.lock())
        {
            track->Detach();
        }
    }
}

void TracksChannel::Stop(quicr::Session& session)
{
    Detach();
    // Accept does not add any more after Detach
    std::vector<std::weak_ptr<PushedTrack>> tracks;
    {
        std::lock_guard lock(mutex);
        tracks.swap(pushed_tracks);
    }

    const auto try_to = [this](const auto& function) {
        try
        {
            function();
        }
        catch (const std::exception& ex)
        {
            NET_LOG_ERROR("Channel %d unsubscribe failed: %.100s", (int)channel_id, ex.what());
        }
    };
    try_to([&] { session.UnsubscribeNamespace(Get<TracksChannel>()); });
    // The tracks do not end with the subscription for the namespace
    for (const auto& pushed : tracks)
    {
        if (const auto track = pushed.lock())
        {
            try_to([&] { session.UnsubscribeTrack(track); });
        }
    }
}

std::shared_ptr<TracksChannel> TracksChannel::Renew() const
{
    return std::make_shared<TracksChannel>(GetPrefix(), channel_id, ui_layer, object_cache);
}

void TracksChannel::StatusChanged(const Status status)
{
    NET_LOG_INFO("Channel %d subscribe tracks status %d", (int)channel_id, (int)status);

    switch (status)
    {
    case Status::kOk:
    {
        std::lock_guard lock(mutex);
        SetState(ui_moq::ChannelState::Ready);
        break;
    }
    case Status::kNotSubscribed:
        // The connection was lost, or the relay ended this, and libquicr does not say which. This
        // is subscribed again when the relay is back, or when UI sets up the channel again.
        End(ui_moq::ChannelState::Pending);
        break;
    case Status::kError:
        End(ui_moq::ChannelState::Error);
        break;
    }
}

void TracksChannel::RequestError(const quicr::ErrorCode error_code, const std::string reason)
{
    NET_LOG_ERROR("Channel %d relay sent error %d", (int)channel_id, (int)error_code);
    SubscribeFailed(reason.c_str());
}

void TracksChannel::End(const ui_moq::ChannelState new_state)
{
    std::lock_guard lock(mutex);
    ended = true;
    SetState(new_state);
}

void TracksChannel::SetState(const ui_moq::ChannelState new_state)
{
    if (state == new_state)
    {
        return;
    }
    state = new_state;
    SendState();
}

void TracksChannel::SendState()
{
    if (detached)
    {
        return;
    }
    ui_layer.Reply(static_cast<uint16_t>(ui_net_link::NetToUi::MoqChannelStatus),
                   ui_moq::EncodeChannelStatus(channel_id, state));
}

#endif

// Chat text has to arrive, so use streams. The time to live can not be more than
// time_queue_max_duration in the config of the transport.
static constexpr uint8_t Publish_Priority = 2;
static constexpr uint32_t Publish_Ttl_Ms = 5000;

ChannelWriter::ChannelWriter(const quicr::FullTrackName& full_track_name,
                             const uint16_t channel_id,
                             Serial& ui_layer,
                             const quicr::messages::Location largest_location) :
#if HACTAR_LEGACY_LIBQUICR
    PublishTrackHandler(full_track_name,
                        quicr::TrackMode::kStream,
                        Publish_Priority,
                        Publish_Ttl_Ms,
                        std::nullopt,
                        largest_location),
#else
    PublishTrackHandler(full_track_name,
                        quicr::TrackMode::kStream,
                        Publish_Priority,
                        Publish_Priority,
                        Publish_Ttl_Ms,
                        std::nullopt,
                        largest_location),
#endif
    channel_id(channel_id),
    ui_layer(ui_layer),
    published(false),
    ended(false),
    state(ui_moq::ChannelState::Pending),
    detached(false)
{
}

void ChannelWriter::ReportState()
{
    std::lock_guard lock(state_mutex);
    SendState();
}

void ChannelWriter::Push(const uint64_t group_id,
                         const uint64_t object_id,
                         std::span<const uint8_t> payload)
{
    {
        std::lock_guard lock(mutex);
        if (waiting.size() >= Max_Waiting)
        {
            NET_LOG_ERROR("Channel %d can not publish yet, dropped oldest object", (int)channel_id);
            waiting.pop_front();
        }
        waiting.push_back({{group_id, object_id}, {payload.begin(), payload.end()}});
    }
    SendWaiting();
}

bool ChannelWriter::BeginPublish()
{
    return !published.exchange(true);
}

void ChannelWriter::PublishFailed(const char* reason)
{
    NET_LOG_ERROR("Channel %d publish failed: %.100s", (int)channel_id, reason);
    End();
    SetState(ui_moq::ChannelState::Error);
}

void ChannelWriter::End()
{
    ended = true;
}

bool ChannelWriter::HasEnded() const
{
    return ended;
}

void ChannelWriter::Detach()
{
    std::lock_guard lock(state_mutex);
    detached = true;
}

std::shared_ptr<ChannelWriter> ChannelWriter::Renew()
{
    Detach();
    auto writer = std::make_shared<ChannelWriter>(GetFullTrackName(), channel_id, ui_layer,
                                                  GetLargestLocation());
    std::lock_guard lock(mutex);
    writer->waiting.swap(waiting);
    return writer;
}

void ChannelWriter::StatusChanged(const Status status)
{
    NET_LOG_INFO("Channel %d publish status %d", (int)channel_id, (int)status);

    switch (status)
    {
    case Status::kOk:
    case Status::kNewGroupRequested:
    case Status::kSubscriptionUpdated:
        SetState(ui_moq::ChannelState::Ready);
        SendWaiting();
        break;
    case Status::kPaused:
    case Status::kNoSubscribers:
        // The relay has the track, and objects wait until it wants them
        SetState(ui_moq::ChannelState::Ready);
        break;
    case Status::kPendingAnnounceResponse:
    case Status::kPendingPublishOk:
        SetState(ui_moq::ChannelState::Pending);
        break;
    case Status::kNotConnected:
        // This is published again when the relay is back
        End();
        SetState(ui_moq::ChannelState::Pending);
        break;
    default:
        End();
        SetState(ui_moq::ChannelState::Error);
        break;
    }
}

void ChannelWriter::RequestError(const ErrorCode error_code, const std::string reason)
{
    NET_LOG_ERROR("Channel %d relay rejected publish, error %d", (int)channel_id, (int)error_code);
    PublishFailed(reason.c_str());
    // The next object from UI tries again, but do not try with these for ever
    std::lock_guard lock(mutex);
    waiting.clear();
}

void ChannelWriter::SetState(const ui_moq::ChannelState new_state)
{
    std::lock_guard lock(state_mutex);
    if (state == new_state)
    {
        return;
    }
    state = new_state;
    SendState();
}

void ChannelWriter::SendState()
{
    if (detached)
    {
        return;
    }
    ui_layer.Reply(static_cast<uint16_t>(ui_net_link::NetToUi::MoqChannelStatus),
                   ui_moq::EncodeChannelStatus(channel_id, state));
}

void ChannelWriter::SendWaiting()
{
    std::lock_guard lock(mutex);
    while (!waiting.empty() && !ended && CanPublish())
    {
        Send(waiting.front());
        waiting.pop_front();
    }
}

void ChannelWriter::Send(const Object& object)
try
{
    // There is a stream for each group. The ids in a stream have to go up, and libquicr sends the
    // wrong id if they do not. UI starts its ids again when it restarts, so use a new stream then.
    if (last_sent && (object.id.group != last_sent->group || object.id.object <= last_sent->object))
    {
        EndSubgroup(last_sent->group, 0);
    }
    last_sent = object.id;

    quicr::ObjectHeaders headers{};
    headers.group_id = object.id.group;
    headers.object_id = object.id.object;
    headers.payload_length = object.payload.size();

    if (const auto status = PublishObject(headers, object.payload);
        status != PublishObjectStatus::kOk)
    {
        NET_LOG_ERROR("Channel %d publish of group %llu object %llu failed, status %d",
                      (int)channel_id, (unsigned long long)object.id.group,
                      (unsigned long long)object.id.object, (int)status);
        // The stream can be closed, so use a new one for the next object
        EndSubgroup(object.id.group, 0, false);
    }
}
catch (const std::exception& ex)
{
    NET_LOG_ERROR("Channel %d publish failed: %.100s", (int)channel_id, ex.what());
}
