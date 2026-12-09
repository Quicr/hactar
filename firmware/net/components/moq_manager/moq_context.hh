#pragma once

#include "config_state.hh"
#include "moq_session.hh"
#include "net.hh"
#include "serial.hh"

#if !HACTAR_LEGACY_LIBQUICR
#include <quicr/session_manager.h>
#endif

#include <memory>
#include <mutex>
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
    mutable std::mutex tracks_mutex;
#if HACTAR_LEGACY_LIBQUICR
    std::shared_ptr<moq::Session> session;
#else
    std::shared_ptr<moq::SessionCallbacks> callbacks;
    quicr::SessionManager session_mgr;
    std::weak_ptr<quicr::Session> weak_session;
#endif
};
