#include "moq_channel.hh"
#include "ui_net_link.hh"

using namespace moq;

Channel::Channel(const quicr::FullTrackName& full_track_name,
                 const uint16_t channel_id,
                 Serial& ui_layer) :
    SubscribeTrackHandler(full_track_name, 3, quicr::messages::GroupOrder::kAscending),
    channel_id(channel_id),
    ui_layer(ui_layer),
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
