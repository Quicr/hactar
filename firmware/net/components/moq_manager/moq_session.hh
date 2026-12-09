#ifndef __MOQT_SESSION__
#define __MOQT_SESSION__

#include "constants.hh"
#include "moq_track_reader.hh"
#include "moq_track_writer.hh"
#include "serial.hh"
#define QUICR_ACTIVE_LOG_LEVEL QUICR_LOG_OFF
#include <quicr/log.h>
#include <quicr/session_callbacks.h>
#include <atomic>
#include <mutex>

namespace moq
{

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
    std::atomic<quicr::Logger::Level> min_level;
};

class SessionCallbacks : public quicr::Session::ClientCallbacks
{
    SessionCallbacks(Serial& ui_layer,
                     std::vector<std::shared_ptr<TrackReader>>& readers,
                     std::vector<std::shared_ptr<TrackWriter>>& writers,
                     std::mutex& tracks_mutex);

public:
    ~SessionCallbacks() override = default;

    static std::shared_ptr<SessionCallbacks>
    Create(Serial& ui_layer,
           std::vector<std::shared_ptr<TrackReader>>& readers,
           std::vector<std::shared_ptr<TrackWriter>>& writers,
           std::mutex& tracks_mutex)
    {
        return std::shared_ptr<SessionCallbacks>(
            new SessionCallbacks(ui_layer, readers, writers, tracks_mutex));
    }

    void StatusChanged(const std::shared_ptr<quicr::Session>& session,
                       quicr::Session::Status status) override;

private:
    Serial& ui_layer;
    std::vector<std::shared_ptr<TrackReader>>& readers;
    std::vector<std::shared_ptr<TrackWriter>>& writers;
    std::mutex& tracks_mutex;
};

} // namespace moq
#endif
