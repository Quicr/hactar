#include "moq_context.hh"
#include "logger.hh"
#include "peripherals.hh"
#include "task_helpers.hh"
#include "utils.hh"
#include <functional>
#include <future>
#include <thread>

// Runs the function on a pthread and waits for it. libquicr uses the id of the current thread when
// it sends something, and ESP-IDF asserts in pthread_self if that is a FreeRTOS task that was not
// made as a pthread, such as the main task and the link packet tasks.
static void RunOnPthread(std::function<void()> function)
try
{
    using Call = std::packaged_task<void()>;
    auto call = std::make_unique<Call>(std::move(function));
    auto done = call->get_future();

    const auto run = [](void* param) { (*std::unique_ptr<Call>(static_cast<Call*>(param)))(); };
    std::thread thread;
    task_helpers::Start_PSRAM_Thread(run, call.get(), thread, 32000, 10);
    call.release(); // the thread deletes it

    // Do not join, as that waits for a task notification, and the UART sends those to the link
    // packet tasks too.
    thread.detach();
    done.get();
}
catch (const std::exception& ex)
{
    NET_LOG_ERROR("Exception in MoQ call: %.100s", ex.what());
}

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
            for (auto& [_, tracks] : channels)
            {
                moq::ConnectChannel(*session, tracks);
            }
        }
        return session != nullptr;
    });
    return connect.get();
#endif
}

void MoqContext::Disconnect()
{
    RunOnPthread([&] {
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

            for (auto& [channel_id, tracks] : channels)
            {
                // Start again with new ones, that wait for the next session
                if (auto& channel = tracks.reader)
                {
                    channel->Detach();
                    session->UnsubscribeTrack(channel);
                    channel = std::make_shared<moq::Channel>(tracks.full_track_name, channel_id,
                                                             ui_layer, object_cache);
                    channel->ReportState();
                }

                if (auto& writer = tracks.writer)
                {
                    writer->Detach();
                    session->UnpublishTrack(writer);
                    writer->End();
                    writer = writer->Renew();
                    writer->ReportState();
                }

#if !HACTAR_LEGACY_LIBQUICR
                if (auto& tracks_reader = tracks.tracks_reader)
                {
                    tracks_reader->Stop(*session);
                    tracks_reader = tracks_reader->Renew();
                    tracks_reader->ReportState();
                }
#endif
            }
        }

        session->Disconnect();
#if HACTAR_LEGACY_LIBQUICR
        session.reset();
#else
        weak_session.reset();
#endif
        gpio_set_level(NET_LED_B, 1);
    });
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
    RunOnPthread([&] {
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
    });
}

void MoqContext::UpdateChannelTracks(ConfigState& config)
{
    RunOnPthread([&] {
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
    });
}

void MoqContext::SetupChannel(const uint16_t channel_id,
                              const ui_moq::ChannelType type,
                              const quicr::FullTrackName& full_track_name)
{
#if HACTAR_LEGACY_LIBQUICR
    if (type == ui_moq::ChannelType::SubscribeTracks)
    {
        NET_LOG_ERROR("Channel %d: legacy libquicr has no subscribe tracks", (int)channel_id);
        return;
    }
#endif

    RunOnPthread([&] {
        std::lock_guard lock(tracks_mutex);
#if HACTAR_LEGACY_LIBQUICR
        using Session = moq::Session;
#else
        using Session = quicr::Session;
        const auto session = weak_session.lock();
#endif
        const bool ready = session && session->GetStatus() == Session::Status::kReady;

        auto& tracks = channels[channel_id];
        // UI sets up its channels again each time that the relay connects, so this can be the same
        // one
        bool is_set_up = tracks.reader || tracks.writer;
#if !HACTAR_LEGACY_LIBQUICR
        is_set_up = is_set_up || tracks.tracks_reader;
#endif
        const bool same_track = is_set_up && tracks.type == type
                             && tracks.full_track_name.name_space == full_track_name.name_space
                             && tracks.full_track_name.name == full_track_name.name;

        if (tracks.writer && !same_track)
        {
            tracks.writer->Detach();
            if (ready)
            {
                try
                {
                    session->UnpublishTrack(tracks.writer);
                }
                catch (const std::exception& ex)
                {
                    NET_LOG_ERROR("Channel %d unpublish failed: %s", (int)channel_id, ex.what());
                }
            }
            tracks.writer.reset();
        }
        if (tracks.reader && (!same_track || tracks.reader->HasFailed()))
        {
            tracks.reader->Detach();
            if (ready)
            {
                try
                {
                    session->UnsubscribeTrack(tracks.reader);
                }
                catch (const std::exception& ex)
                {
                    NET_LOG_ERROR("Channel %d unsubscribe failed: %s", (int)channel_id, ex.what());
                }
            }
            tracks.reader.reset();
        }
#if !HACTAR_LEGACY_LIBQUICR
        if (tracks.tracks_reader && (!same_track || tracks.tracks_reader->HasEnded()))
        {
            tracks.tracks_reader->Detach();
            if (ready)
            {
                tracks.tracks_reader->Stop(*session);
            }
            tracks.tracks_reader.reset();
        }
#endif

        tracks.type = type;
        tracks.full_track_name = full_track_name;
        if (type == ui_moq::ChannelType::Publish)
        {
            if (!tracks.writer)
            {
                tracks.writer =
                    std::make_shared<moq::ChannelWriter>(full_track_name, channel_id, ui_layer);
            }
            else if (tracks.writer->HasEnded())
            {
                tracks.writer = tracks.writer->Renew();
            }
            tracks.writer->ReportState();
        }
#if !HACTAR_LEGACY_LIBQUICR
        else if (type == ui_moq::ChannelType::SubscribeTracks)
        {
            if (!tracks.tracks_reader)
            {
                tracks.tracks_reader = std::make_shared<moq::TracksChannel>(
                    full_track_name.name_space, channel_id, ui_layer, object_cache);
            }
            tracks.tracks_reader->ReportState();
        }
#endif
        else
        {
            if (!tracks.reader)
            {
                tracks.reader = std::make_shared<moq::Channel>(full_track_name, channel_id,
                                                               ui_layer, object_cache);
            }
            tracks.reader->ReportState();
        }

        if (ready)
        {
            moq::ConnectChannel(*session, tracks);
        }
    });
}

void MoqContext::PublishObject(const uint16_t channel_id,
                               const uint64_t group_id,
                               const uint64_t object_id,
                               std::span<const uint8_t> payload)
{
    RunOnPthread([&] {
        std::lock_guard lock(tracks_mutex);
        const auto it = channels.find(channel_id);
        if (it == channels.end())
        {
            NET_LOG_ERROR("Channel %d is not set up, can not publish", (int)channel_id);
            return;
        }

        auto& tracks = it->second;
        if (!tracks.writer)
        {
            NET_LOG_ERROR("Channel %d is not a publish channel, can not publish", (int)channel_id);
            return;
        }

#if HACTAR_LEGACY_LIBQUICR
        using Session = moq::Session;
#else
        using Session = quicr::Session;
        const auto session = weak_session.lock();
#endif
        if (session && session->GetStatus() == Session::Status::kReady)
        {
            moq::PublishChannel(*session, tracks);
        }
        tracks.writer->Push(group_id, object_id, payload);
    });
}

std::optional<std::vector<uint8_t>> MoqContext::GetPayload(const ui_moq::ObjectId& id) const
{
    auto object = object_cache.Get(id);
    if (!object)
    {
        return std::nullopt;
    }
    return std::move(object->payload);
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
