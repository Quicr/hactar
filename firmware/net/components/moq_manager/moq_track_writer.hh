// SPDX-FileCopyrightText: Copyright (c) 2024 Cisco Systems
// SPDX-License-Identifier: BSD-2-Clause

#ifndef __MOQ_TRACK_WRITER__
#define __MOQ_TRACK_WRITER__

#include "config_state.hh"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "logger.hh"
#include "net.hh"

#if HACTAR_LEGACY_LIBQUICR
#include <quicr/publish_track_handler.h>
#else
#include <quicr/handlers/publish_track_handler.h>
#endif

#include <atomic>
#include <thread>

namespace moq
{
class TrackWriter : public quicr::PublishTrackHandler
{
public:
    TrackWriter(const quicr::FullTrackName& full_track_name,
                quicr::TrackMode track_mode,
                uint8_t default_priority,
                uint32_t default_ttl,
                const ConfigState& config,
                const Runtime& runtime);

    virtual ~TrackWriter();

    void Start();

    void Stop();

    void StatusChanged(Status status) override;
    void PushObject(const uint8_t* bytes, const uint32_t len, const uint64_t timestamp);

    struct link_data_obj
    {
        quicr::ObjectHeaders headers = {
            0,
            0,
            0,
            0,
            quicr::ObjectStatus::kAvailable,
            2 /*priority*/,
            3000 /* ttl */,
            std::nullopt,
            std::nullopt,
            std::nullopt,
        };
        std::vector<uint8_t> data;
    };

    const std::string& GetTrackName() const noexcept;

private:
    static void PublishTask(void* params);
    std::string track_name;
    const ConfigState& config;
    const Runtime& runtime;

    std::deque<moq::TrackWriter::link_data_obj> moq_objs;
    uint64_t object_id;

    std::atomic_bool is_running;
    std::mutex task_mutex;
    std::mutex obj_mux;
    std::thread task_thread;
};
} // namespace moq

#endif
