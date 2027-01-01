#pragma once

#include "config_state.hh"
#include "moq_channel.hh"
#include "moq_object_cache.hh"
#include "moq_session.hh"
#include "net.hh"
#include "serial.hh"
#if !HACTAR_LEGACY_LIBQUICR
#include <quicr/session_manager.h>
#endif
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

class MoqContext
{
public:
    MoqContext(Serial& ui_layer, const Runtime& runtime, const Diagnostics& diagnostics);

    bool Connect(const quicr::ClientConfig& config);
    void Disconnect();
    void Reconnect(const quicr::ClientConfig& config);

    bool Connected() const;

    void UpdateAITracks(ConfigState& config);
    void UpdateChannelTracks(ConfigState& config);

    // Publishes or subscribes to the track, now or when the relay is connected. For SubscribeTracks
    // this is for all the tracks in the namespace, and the track name is not used. UI is told about
    // the state of the channel, now and each time that it changes.
    void SetupChannel(uint16_t channel_id,
                      ui_moq::ChannelType type,
                      const quicr::FullTrackName& full_track_name);

    // Publishes an object on the track of a publish channel, now or when the relay is ready for it.
    void PublishObject(uint16_t channel_id,
                       uint64_t group_id,
                       uint64_t object_id,
                       std::span<const uint8_t> payload);

    // Returns the payload of an object that was received on a channel, or nullopt if it is not in
    // the cache.
    std::optional<std::vector<uint8_t>> GetPayload(const ui_moq::ObjectId& id) const;

    void
    PushAudioFrame(uint8_t channel_id, const uint8_t* payload, uint32_t length, uint64_t timestamp);

private:
    std::shared_ptr<moq::TrackReader>
    CreateReadTrack(const std::string& channel_name,
                    const std::vector<std::string>& track_namespace,
                    const std::string& trackname,
                    const std::string& codec);
    std::shared_ptr<moq::TrackWriter>
    CreateWriteTrack(const std::string& channel_name,
                     const std::vector<std::string>& track_namespace,
                     const std::string& trackname,
                     const std::string& codec,
                     const ConfigState& config);

    Serial& ui_layer;
    const Runtime& runtime;
    const Diagnostics& diagnostics;
    std::vector<std::shared_ptr<moq::TrackReader>> readers;
    std::vector<std::shared_ptr<moq::TrackWriter>> writers;
    // The most recent objects from the relay, for UI to get
    moq::ObjectCache object_cache;
    // The channels that UI has set up, by channel id
    std::map<uint16_t, moq::ChannelTracks> channels;
    mutable std::mutex tracks_mutex;
#if HACTAR_LEGACY_LIBQUICR
    std::shared_ptr<moq::Session> session;
#else
    std::shared_ptr<moq::SessionCallbacks> callbacks;
    quicr::SessionManager session_mgr;
    std::weak_ptr<quicr::Session> weak_session;
#endif
};
