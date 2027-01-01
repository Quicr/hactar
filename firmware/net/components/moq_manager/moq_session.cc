#include "moq_session.hh"
#include "logger.hh"
#include "peripherals.hh"
#include "ui_net_link.hh"
#include <driver/gpio.h>
#include <algorithm>
#include <mutex>

using namespace moq;

#if HACTAR_LEGACY_LIBQUICR

Session::Session(const quicr::ClientConfig& config,
                 Serial& ui_layer,
                 std::vector<std::shared_ptr<TrackReader>>& readers,
                 std::vector<std::shared_ptr<TrackWriter>>& writers,
                 std::map<uint16_t, ChannelTracks>& channels,
                 std::mutex& tracks_mutex) :
    quicr::Client(config),
    ui_layer(ui_layer),
    readers(readers),
    writers(writers),
    channels(channels),
    tracks_mutex(tracks_mutex)
{
}

void Session::StatusChanged(Status status)
{
    NET_LOG_INFO("MoQ legacy session status %d", static_cast<int>(status));

    if (status == Status::kReady)
    {
        std::lock_guard lock(tracks_mutex);
        for (const auto& reader : readers)
        {
            if (reader)
            {
                SubscribeTrack(reader);
            }
        }

        for (const auto& writer : writers)
        {
            if (writer)
            {
                PublishTrack(writer);
            }
        }

        for (auto& [_, tracks] : channels)
        {
            ConnectChannel(*this, tracks);
        }
        gpio_set_level(NET_LED_G, 1);
        gpio_set_level(NET_LED_B, 0);
    }
    else if (status == Status::kNotConnected || status == Status::kFailedToConnect
             || status == Status::kInternalError || status == Status::kInvalidParams)
    {
        gpio_set_level(NET_LED_B, 1);
    }
    else
    {
        return;
    }

    link_packet_t packet;
    packet.type = static_cast<uint16_t>(ui_net_link::NetToUi::MoqRelayStatus);
    packet.length = 1;
    packet.payload[0] = status == Status::kReady;
    ui_layer.Write(packet);
}

#else

SessionCallbacks::SessionCallbacks(Serial& ui_layer,
                                   std::vector<std::shared_ptr<TrackReader>>& readers,
                                   std::vector<std::shared_ptr<TrackWriter>>& writers,
                                   std::map<uint16_t, ChannelTracks>& channels,
                                   std::mutex& tracks_mutex) :
    ui_layer(ui_layer),
    readers(readers),
    writers(writers),
    channels(channels),
    tracks_mutex(tracks_mutex)
{
}

void SessionCallbacks::StatusChanged(const std::shared_ptr<quicr::Session>& session,
                                     quicr::Session::Status status)
{
    NET_LOG_INFO("MoQ session status %d", static_cast<int>(status));

    if (status == quicr::Session::Status::kReady)
    {
        std::lock_guard lock(tracks_mutex);
        for (const auto& reader : readers)
        {
            if (reader)
            {
                session->SubscribeTrack(reader);
            }
        }

        for (const auto& writer : writers)
        {
            if (writer)
            {
                session->PublishTrack(writer);
            }
        }

        for (auto& [_, tracks] : channels)
        {
            ConnectChannel(*session, tracks);
        }
        gpio_set_level(NET_LED_G, 1);
        gpio_set_level(NET_LED_B, 0);
    }
    else if (status == quicr::Session::Status::kNotConnected
             || status == quicr::Session::Status::kFailedToConnect
             || status == quicr::Session::Status::kInternalError
             || status == quicr::Session::Status::kInvalidParams)
    {
        gpio_set_level(NET_LED_B, 1);
    }
    else
    {
        return;
    }

    link_packet_t packet;
    packet.type = static_cast<uint16_t>(ui_net_link::NetToUi::MoqRelayStatus);
    packet.length = 1;
    packet.payload[0] = status == quicr::Session::Status::kReady;
    ui_layer.Write(packet);
}

quicr::Reply<const quicr::PublishResponse, quicr::PublishErrorCode>
SessionCallbacks::PublishReceived(const std::shared_ptr<quicr::Session>& session,
                                  const quicr::RequestInfo& request,
                                  const quicr::PublishAttributes& publish_attributes,
                                  std::weak_ptr<quicr::SubscribeNamespaceHandler> sub_ns_handler)
{
    // Do not lock tracks_mutex here. Another thread can have that while it waits for libquicr.
    if (const auto channel = std::dynamic_pointer_cast<TracksChannel>(sub_ns_handler.lock()))
    {
        return channel->Accept(*session, request, publish_attributes);
    }
    return Callbacks::PublishReceived(session, request, publish_attributes, sub_ns_handler);
}

std::shared_ptr<NetLogger> moq::NetLogger::Get()
{
    static std::shared_ptr<NetLogger> logger = std::make_shared<NetLogger>(Private{});
    return logger;
}

void moq::NetLogger::Log(quicr::Logger::Level level, std::string_view msg, std::source_location)
{
    if (level < min_level.load(std::memory_order_relaxed))
    {
        return;
    }

    std::lock_guard _(mutex);

    const int length =
        static_cast<int>(std::min(msg.size(), static_cast<size_t>(MAX_LOG_LENGTH - 1)));

    switch (level)
    {
    case Level::Error:
        [[fallthrough]];
    case Level::Critical:
        ESP_LOGE(TAG, "%.*s", length, msg.data());
        break;
    case Level::Warn:
        ESP_LOGW(TAG, "%.*s", length, msg.data());
        break;
    case Level::Info:
        ESP_LOGI(TAG, "%.*s", length, msg.data());
        break;
    case Level::Debug:
        [[fallthrough]];
    case Level::Trace:
        ESP_LOGD(TAG, "%.*s", length, msg.data());
        break;
    case Level::Off:
        break;
    }
}

#endif
