// SPDX-FileCopyrightText: Copyright (c) 2024 Cisco Systems
// SPDX-License-Identifier: BSD-2-Clause

#include "moq_track_writer.hh"

#include "logger.hh"
#include "macros.hh"
#include "net.hh"
#include "task_helpers.hh"
#include "utils.hh"

#include <cstdint>
#include <mutex>

using namespace moq;

TrackWriter::TrackWriter(const quicr::FullTrackName& full_track_name,
                         quicr::TrackMode track_mode,
                         uint8_t default_priority,
                         uint32_t default_ttl,
                         const ConfigState& config,
                         const Runtime& runtime) :
#if HACTAR_LEGACY_LIBQUICR
    quicr::PublishTrackHandler(full_track_name, track_mode, default_priority, default_ttl),
#else
    quicr::PublishTrackHandler(
        full_track_name, track_mode, default_priority, default_priority, default_ttl),
#endif
    track_name(std::string(full_track_name.name_space.begin(), full_track_name.name_space.end())
               + std::string(full_track_name.name.begin(), full_track_name.name.end())),
    config(config),
    runtime(runtime),
    moq_objs(0),
    object_id(0),
    is_running(false),
    task_mutex(),
    obj_mux(),
    task_thread()
{
}

TrackWriter::~TrackWriter()
{
    Stop();
}

void TrackWriter::Start()
{
    if (task_thread.joinable())
    {
        NET_LOG_INFO("Moq writer has already started");
        return;
    }

    is_running = true;
    task_helpers::Start_PSRAM_Thread(PublishTask, this, task_thread, 64000, 10);
}

void TrackWriter::Stop()
{
    if (!task_thread.joinable())
    {
        return;
    }

    NET_LOG_WARN("Stopping writer");
    is_running = false;

    std::lock_guard<std::mutex> _(task_mutex);
    task_thread.join();

    NET_LOG_WARN("Stopped writer");
}

void TrackWriter::StatusChanged(TrackWriter::Status status)
{
    switch (status)
    {
    case Status::kOk:
    {
        if (auto track_alias = GetTrackAlias(); track_alias.has_value())
        {
            NET_LOG_INFO("Publish track alias: %u is ready to send", track_alias.value());
        }
        break;
    }
    case Status::kNoSubscribers:
    {
        if (auto track_alias = GetTrackAlias(); track_alias.has_value())
        {
            NET_LOG_INFO("Publish track alias: %u has no subscribers", track_alias.value());
        }
        break;
    }
    case Status::kSubscriptionUpdated:
    {
        if (auto track_alias = GetTrackAlias(); track_alias.has_value())
        {
            NET_LOG_INFO("Publish track alias: %u has updated subscription", track_alias.value());
        }
        break;
    }
    default:
        if (auto track_alias = GetTrackAlias(); track_alias.has_value())
        {
            NET_LOG_INFO("Publish track alias: %u status %d", track_alias.value(),
                         static_cast<int>(status));
        }
        break;
    }
}

void TrackWriter::PushObject(const uint8_t* bytes, const uint32_t len, const uint64_t timestamp)
{
    auto time_bytes = quicr::AsBytes(timestamp);

    std::lock_guard<std::mutex> _(obj_mux);
    auto user_id_bytes = quicr::AsBytes(config.user_id.stored);

    auto& obj = moq_objs.emplace_back();
    obj.headers.group_id = runtime.device_id;
    obj.headers.object_id = object_id++;
    obj.headers.payload_length = len;
    obj.headers.immutable_extensions = quicr::Extensions{};
    obj.headers.immutable_extensions.value()[2].emplace_back().assign(time_bytes.begin(),
                                                                      time_bytes.end());

    obj.headers.immutable_extensions.value()[8].emplace_back().assign(user_id_bytes.begin(),
                                                                      user_id_bytes.end());

    obj.data.assign(bytes, bytes + len);
}

const std::string& TrackWriter::GetTrackName() const noexcept
{
    return track_name;
}

void TrackWriter::PublishTask(void* params)
{
    TrackWriter* writer = static_cast<TrackWriter*>(params);
    std::lock_guard<std::mutex> _(writer->task_mutex);

    while (writer->is_running)
    {
        uint32_t next_print = 0;
        while (!writer->CanPublish() && writer->is_running)
        {
            if (esp_timer_get_time_ms() > next_print)
            {
                NET_LOG_DEBUG("Publisher on track %s waiting to for pub ok status %d",
                              writer->track_name.c_str(), (int)writer->GetStatus());
                next_print = esp_timer_get_time_ms() + 2000;
            }
            vTaskDelay(300 / portTICK_PERIOD_MS);
        }

        NET_LOG_INFO("Publishing to track %s (status=%d)", writer->track_name.c_str(),
                     static_cast<int>(writer->GetStatus()));

        while (writer->CanPublish() && writer->is_running)
        {
            try
            {
                // TODO use notifies and then drain the entire moq objs
                vTaskDelay(2 / portTICK_PERIOD_MS);

                if (writer->moq_objs.size() == 0)
                {
                    continue;
                }

                std::lock_guard<std::mutex> _(writer->obj_mux);
                link_data_obj& obj = writer->moq_objs.front();
                obj.headers.group_id++;
                if (auto pub_status = writer->PublishObject(obj.headers, obj.data);
                    pub_status == moq::TrackWriter::PublishObjectStatus::kOk)
                {
                    writer->moq_objs.pop_front();
                }
            }
            catch (const std::exception& e)
            {
                NET_LOG_ERROR("Caught exception: %s", e.what());
            }
            catch (...)
            {
                NET_LOG_ERROR("Caught unknown exception");
            }
        }
    }

    NET_LOG_ERROR("Publish task for %s has exited", writer->track_name.c_str());
}
