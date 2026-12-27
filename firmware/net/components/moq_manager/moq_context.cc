#include "moq_context.hh"
#include "logger.hh"
#include "peripherals.hh"
#include "utils.hh"
#include <future>

MoqContext::MoqContext(Serial& ui_layer, const Runtime& runtime, const Diagnostics& diagnostics) :
    ui_layer(ui_layer),
    runtime(runtime),
    diagnostics(diagnostics),
    readers(static_cast<uint32_t>(ui_net_link::Channel_Id::Count)),
    writers(static_cast<uint32_t>(ui_net_link::Channel_Id::Count) - 1),
#if HACTAR_LEGACY_LIBQUICR
    session(nullptr)
#else
    callbacks(moq::SessionCallbacks::Create(ui_layer, readers, writers, channels, tracks_mutex)),
    session_mgr(moq::NetLogger::Get())
#endif
{
}

bool MoqContext::Connect(const quicr::ClientConfig& config)
{
#if HACTAR_LEGACY_LIBQUICR
    if (session)
    {
        const auto status = session->GetStatus();
        if (status != moq::Session::Status::kNotConnected
            && status != moq::Session::Status::kFailedToConnect
            && status != moq::Session::Status::kInternalError
            && status != moq::Session::Status::kInvalidParams)
        {
            return true;
        }
    }

    auto new_session =
        std::make_shared<moq::Session>(config, ui_layer, readers, writers, channels, tracks_mutex);
    {
        std::lock_guard lock(tracks_mutex);
        session.swap(new_session);
    }
    new_session.reset();
    const auto status = session->Connect();
    return status == moq::Session::Status::kConnecting
        || status == moq::Session::Status::kPendingServerSetup
        || status == moq::Session::Status::kReady;
#else
    auto connect = std::async(std::launch::async, [&] {
        const auto new_session = session_mgr.Connect(config, callbacks);

        std::lock_guard lock(tracks_mutex);
        weak_session = new_session;
        const auto session = new_session.lock();
        if (session && session->GetStatus() == quicr::Session::Status::kReady)
        {
            // For channels that were set up after the session was ready, but before this
            for (const auto& [_, channel] : channels)
            {
                moq::SubscribeChannel(*session, channel);
            }
        }
        return session != nullptr;
    });
    return connect.get();
#endif
}

void MoqContext::Disconnect()
{
#if !HACTAR_LEGACY_LIBQUICR
    auto session = weak_session.lock();
#endif
    if (!session)
    {
        return;
    }

    {
        std::lock_guard lock(tracks_mutex);
        for (const auto& reader : readers)
        {
            if (reader)
            {
                session->UnsubscribeTrack(reader);
            }
        }

        for (const auto& writer : writers)
        {
            if (writer)
            {
                session->UnpublishTrack(writer);
            }
        }

        for (auto& [channel_id, channel] : channels)
        {
            // Start again with a new one, that waits for the next session
            channel->Detach();
            session->UnsubscribeTrack(channel);
            channel =
                std::make_shared<moq::Channel>(channel->GetFullTrackName(), channel_id, ui_layer);
            channel->ReportState();
        }
    }

    session->Disconnect();
#if HACTAR_LEGACY_LIBQUICR
    session.reset();
#else
    weak_session.reset();
#endif
    gpio_set_level(NET_LED_B, 1);
}

void MoqContext::Reconnect(const quicr::ClientConfig& config)
{
    Disconnect();
    Connect(config);
}

bool MoqContext::Connected() const
{
#if HACTAR_LEGACY_LIBQUICR
    using Session = moq::Session;
#else
    using Session = quicr::Session;
    auto session = weak_session.lock();
#endif
    return session && session->GetStatus() == Session::Status::kReady;
}

void MoqContext::UpdateAITracks(ConfigState& config)
{
    const std::string lang = config.language.Load();
    const std::string device_id_str = std::to_string(runtime.device_id);

    if (!config.ai_query_ns.empty() && !lang.empty())
    {
        CreateWriteTrack("ai_audio", config.ai_query_ns, lang, "pcm", config);
    }

    if (!config.ai_audio_response_ns.empty())
    {
        CreateReadTrack("self_ai_audio", config.ai_audio_response_ns, device_id_str, "pcm");
    }

    if (!config.ai_cmd_response_ns.empty())
    {
        CreateReadTrack("self_ai_text", config.ai_cmd_response_ns, device_id_str,
                        "ai_cmd_response:json");
    }
}

void MoqContext::UpdateChannelTracks(ConfigState& config)
{
    const std::string lang = config.language.Load();

    if (config.ptt_channel_ns.empty() || lang.empty())
    {
        NET_LOG_WARN("Cannot update ptt channel tracks: namespace or language empty");
        return;
    }

    CreateWriteTrack("channel", config.ptt_channel_ns, lang, "pcm", config);
    CreateReadTrack("channel", config.ptt_channel_ns, lang, "pcm");

    if (config.chat_channel_ns.empty() || lang.empty())
    {
        NET_LOG_WARN("Cannot update chat channel tracks: namespace or language empty");
        return;
    }

    CreateWriteTrack("channel", config.chat_channel_ns, lang, "ascii", config);
    CreateReadTrack("channel", config.chat_channel_ns, lang, "ascii");
}

void MoqContext::SetupChannel(const uint16_t channel_id,
                              const quicr::FullTrackName& full_track_name)
{
    std::lock_guard lock(tracks_mutex);
#if HACTAR_LEGACY_LIBQUICR
    using Session = moq::Session;
#else
    using Session = quicr::Session;
    const auto session = weak_session.lock();
#endif
    const bool ready = session && session->GetStatus() == Session::Status::kReady;

    auto& channel = channels[channel_id];
    // UI sets up its channels again each time that the relay connects, so this can be the same one
    const bool reuse = channel && !channel->HasFailed()
                    && channel->GetFullTrackName().name_space == full_track_name.name_space
                    && channel->GetFullTrackName().name == full_track_name.name;
    if (!reuse)
    {
        if (channel)
        {
            channel->Detach();
            if (ready)
            {
                try
                {
                    session->UnsubscribeTrack(channel);
                }
                catch (const std::exception& ex)
                {
                    NET_LOG_ERROR("Channel %d unsubscribe failed: %s", (int)channel_id, ex.what());
                }
            }
        }
        channel = std::make_shared<moq::Channel>(full_track_name, channel_id, ui_layer);
    }

    channel->ReportState();
    if (ready)
    {
        moq::SubscribeChannel(*session, channel);
    }
}

void MoqContext::PushAudioFrame(uint8_t channel_id,
                                const uint8_t* payload,
                                uint32_t length,
                                uint64_t timestamp)
{
    if (!Connected())
    {
        NET_LOG_ERROR("Couldn't publish audio frame for channel %d, moq not connected",
                      (int)channel_id);
        return;
    }

    if (channel_id >= writers.size())
    {
        NET_LOG_ERROR("Channel id received for a writer that doesn't exist!");
        return;
    }

    std::shared_ptr<moq::TrackWriter> writer;
    {
        std::lock_guard lock(tracks_mutex);
        writer = writers[channel_id];
    }

    if (writer)
    {
        writer->PushObject(payload, length, timestamp);
    }
}

std::shared_ptr<moq::TrackReader>
MoqContext::CreateReadTrack(const std::string& channel_name,
                            const std::vector<std::string>& track_namespace,
                            const std::string& trackname,
                            const std::string& codec)
try
{
    uint32_t offset = 0;
    if (codec == "pcm")
    {
        offset = channel_name == "self_ai_audio" ? (uint32_t)ui_net_link::Channel_Id::Ptt_Ai
                                                 : (uint32_t)ui_net_link::Channel_Id::Ptt;
    }
    else if (codec == "ascii")
    {
        offset = (uint32_t)ui_net_link::Channel_Id::Chat;
    }
    else if (codec == "ai_cmd_response:json")
    {
        offset = (uint32_t)ui_net_link::Channel_Id::Chat_Ai;
    }
    else
    {
        NET_LOG_ERROR("Unknown reader channel %s", codec.c_str());
        return nullptr;
    }

    const auto desired_ftn = moq::MakeFullTrackName(track_namespace, trackname);

    std::lock_guard lock(tracks_mutex);
#if HACTAR_LEGACY_LIBQUICR
    using Session = moq::Session;
#else
    using Session = quicr::Session;
    auto session = weak_session.lock();
#endif
    const auto session_ready = [&] {
        return session && session->GetStatus() == Session::Status::kReady;
    };
    if (readers[offset] != nullptr)
    {
        const auto existing_ftn = readers[offset]->GetFullTrackName();
        if (existing_ftn.name_space == desired_ftn.name_space
            && existing_ftn.name == desired_ftn.name)
        {
            NET_LOG_INFO("Reader on %d already exists with same track, reusing", offset);
            return readers[offset];
        }
        NET_LOG_WARN("Reader on %d already exists with different track, replacing", offset);
        if (session_ready())
        {
            session->UnsubscribeTrack(readers[offset]);
        }
        readers[offset]->Stop();
    }

    NET_LOG_WARN("Create reader %s:%s idx %d", channel_name.c_str(), codec.c_str(), offset);
    readers[offset] =
        std::make_shared<moq::TrackReader>(desired_ftn, ui_layer, codec, runtime, diagnostics);
    readers[offset]->Start();

    if (session_ready())
    {
        session->SubscribeTrack(readers[offset]);
    }
    return readers[offset];
}
catch (const std::exception& ex)
{
    NET_LOG_ERROR("Exception in sub %s", ex.what());
    return nullptr;
}

std::shared_ptr<moq::TrackWriter>
MoqContext::CreateWriteTrack(const std::string& channel_name,
                             const std::vector<std::string>& track_namespace,
                             const std::string& trackname,
                             const std::string& codec,
                             const ConfigState& config)
try
{
    uint32_t offset = 0;
    if (codec == "pcm")
    {
        offset = channel_name == "ai_audio" ? (uint32_t)ui_net_link::Channel_Id::Ptt_Ai
                                            : (uint32_t)ui_net_link::Channel_Id::Ptt;
    }
    else if (codec == "ascii")
    {
        offset = (uint32_t)ui_net_link::Channel_Id::Chat;
    }
    else
    {
        NET_LOG_ERROR("Unknown writer channel");
        return nullptr;
    }

    const auto desired_ftn = moq::MakeFullTrackName(track_namespace, trackname);

    std::lock_guard lock(tracks_mutex);
#if HACTAR_LEGACY_LIBQUICR
    using Session = moq::Session;
#else
    using Session = quicr::Session;
    auto session = weak_session.lock();
#endif
    const auto session_ready = [&] {
        return session && session->GetStatus() == Session::Status::kReady;
    };
    if (writers[offset] != nullptr)
    {
        const auto existing_ftn = writers[offset]->GetFullTrackName();
        if (existing_ftn.name_space == desired_ftn.name_space
            && existing_ftn.name == desired_ftn.name)
        {
            NET_LOG_INFO("Writer on %d already exists with same track, reusing", offset);
            return writers[offset];
        }
        NET_LOG_WARN("Writer on %d already exists with different track, replacing", offset);
        if (session_ready())
        {
            session->UnpublishTrack(writers[offset]);
        }
        writers[offset]->Stop();
    }

    NET_LOG_WARN("Create writer %s:%s idx %d", channel_name.c_str(), codec.c_str(), offset);
    writers[offset] = std::make_shared<moq::TrackWriter>(desired_ftn, quicr::TrackMode::kDatagram,
                                                         2, 100, config, runtime);
    writers[offset]->Start();

    if (session_ready())
    {
        session->PublishTrack(writers[offset]);
    }
    return writers[offset];
}
catch (const std::exception& ex)
{
    NET_LOG_ERROR("Exception in pub %s", ex.what());
    return nullptr;
}
