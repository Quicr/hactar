#ifndef __MOQT_SESSION__
#define __MOQT_SESSION__

#include "constants.hh"
#include "moq_channel.hh"
#include "moq_track_reader.hh"
#include "moq_track_writer.hh"
#include "serial.hh"
#if HACTAR_LEGACY_LIBQUICR
#include <quicr/client.h>
#else
#include <quicr/log.h>
#include <quicr/session.h>
#endif
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace moq
{

#if HACTAR_LEGACY_LIBQUICR

class Session : public quicr::Client
{
public:
    Session(const quicr::ClientConfig& config,
            Serial& ui_layer,
            std::vector<std::shared_ptr<TrackReader>>& readers,
            std::vector<std::shared_ptr<TrackWriter>>& writers,
            std::map<uint16_t, ChannelTracks>& channels,
            std::mutex& tracks_mutex);

    ~Session() override = default;

    void StatusChanged(Status status) override;

private:
    Serial& ui_layer;
    std::vector<std::shared_ptr<TrackReader>>& readers;
    std::vector<std::shared_ptr<TrackWriter>>& writers;
    std::map<uint16_t, ChannelTracks>& channels;
    std::mutex& tracks_mutex;
};

#else

class NetLogger : public quicr::Logger
{
    static constexpr const char* TAG = "[NET]";
    struct Private
    {
        explicit Private() = default;
    };

public:
    explicit NetLogger(Private) :
        min_level(Level::Debug)
    {
    }

    static std::shared_ptr<NetLogger> Get();

    void Log(quicr::Logger::Level level, std::string_view msg, std::source_location) override;

    void SetLevel(quicr::Logger::Level level) override
    {
        min_level.store(level, std::memory_order_relaxed);
    }

private:
    std::mutex mutex;
    std::atomic<quicr::Logger::Level> min_level;
};

class SessionCallbacks : public quicr::Session::Callbacks
{
    SessionCallbacks(Serial& ui_layer,
                     std::vector<std::shared_ptr<TrackReader>>& readers,
                     std::vector<std::shared_ptr<TrackWriter>>& writers,
                     std::map<uint16_t, ChannelTracks>& channels,
                     std::mutex& tracks_mutex);

public:
    ~SessionCallbacks() override = default;

    static std::shared_ptr<SessionCallbacks>
    Create(Serial& ui_layer,
           std::vector<std::shared_ptr<TrackReader>>& readers,
           std::vector<std::shared_ptr<TrackWriter>>& writers,
           std::map<uint16_t, ChannelTracks>& channels,
           std::mutex& tracks_mutex)
    {
        return std::shared_ptr<SessionCallbacks>(
            new SessionCallbacks(ui_layer, readers, writers, channels, tracks_mutex));
    }

    void StatusChanged(const std::shared_ptr<quicr::Session>& session,
                       quicr::Session::Status status) override;

    // The relay does this for each track of a subscribe tracks channel.
    quicr::Reply<const quicr::PublishResponse, quicr::PublishErrorCode>
    PublishReceived(const std::shared_ptr<quicr::Session>& session,
                    const quicr::RequestInfo& request,
                    const quicr::PublishAttributes& publish_attributes,
                    std::weak_ptr<quicr::SubscribeNamespaceHandler> sub_ns_handler) override;

private:
    Serial& ui_layer;
    std::vector<std::shared_ptr<TrackReader>>& readers;
    std::vector<std::shared_ptr<TrackWriter>>& writers;
    std::map<uint16_t, ChannelTracks>& channels;
    std::mutex& tracks_mutex;
};

#endif

} // namespace moq
#endif
