#ifndef __TIME_SYNC__
#define __TIME_SYNC__

#include <cstdint>
#include <optional>
#include <string>

// Gets the real time with SNTP. There can only be one of these, as ESP-IDF only has one SNTP
// client. Only use this from one task.
class TimeSync
{
public:
    static constexpr const char* Default_Server = "time.nist.gov";

    // Uses Default_Server if server is empty
    explicit TimeSync(const std::string& server);

    // The SNTP client keeps a pointer to the name of the server
    TimeSync(const TimeSync&) = delete;
    TimeSync& operator=(const TimeSync&) = delete;

    // Call this about once a second while WiFi is connected. It starts SNTP, and until the first
    // sync it asks again every Retry_Interval_Ms, as the SNTP client waits longer each time that it
    // gets no reply. After that the client syncs every CONFIG_LWIP_SNTP_UPDATE_DELAY by itself.
    void Poll();

    // The time in ms since 1970, or nullopt if there was no sync yet since NET started. The clock
    // keeps running without WiFi.
    std::optional<uint64_t> Now() const;

    // Returns the current time when it should be sent to UI, which is after each sync and once
    // every Report_Interval_Ms, in case UI restarted.
    std::optional<uint64_t> TakeReport();

private:
    // NIST refuses clients that ask more than once every 4 seconds
    static constexpr int64_t Retry_Interval_Ms = 10'000;
    static constexpr int64_t Report_Interval_Ms = 60'000;

    void Start();

    const std::string server;
    bool initialized = false;
    std::optional<int64_t> last_start;
    std::optional<int64_t> last_report;
    uint32_t reported_syncs = 0;
};

#endif
