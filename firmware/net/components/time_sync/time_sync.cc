#include "time_sync.hh"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "logger.hh"
#include "macros.hh"
#include <sys/time.h>
#include <atomic>

// How often the clock was set since NET started
static std::atomic<uint32_t> num_syncs{0};

// This is called by the task of the network stack, so do not do anything here that takes long.
static void OnSync(struct timeval*)
{
    ++num_syncs;
}

TimeSync::TimeSync(const std::string& server) :
    server(server.empty() ? Default_Server : server)
{
}

void TimeSync::Poll()
{
    if (num_syncs > 0)
    {
        return;
    }

    const int64_t now = esp_timer_get_time_ms();
    if (last_start && now - *last_start < Retry_Interval_Ms)
    {
        return;
    }
    last_start = now;
    NET_LOG_WARN("Waiting for time from %s", server.c_str());
    Start();
}

std::optional<uint64_t> TimeSync::Now() const
{
    if (num_syncs == 0)
    {
        return std::nullopt;
    }

    struct timeval now;
    gettimeofday(&now, nullptr);
    return static_cast<uint64_t>(now.tv_sec) * 1000 + now.tv_usec / 1000;
}

std::optional<uint64_t> TimeSync::TakeReport()
{
    const uint32_t syncs = num_syncs;
    if (syncs == 0)
    {
        return std::nullopt;
    }

    const int64_t now = esp_timer_get_time_ms();
    if (syncs == reported_syncs && last_report && now - *last_report < Report_Interval_Ms)
    {
        return std::nullopt;
    }

    const auto time = Now();
    if (syncs != reported_syncs)
    {
        NET_LOG_INFO("Time synced, %llu ms since 1970", (unsigned long long)*time);
    }
    reported_syncs = syncs;
    last_report = now;
    return time;
}

void TimeSync::Start()
{
    esp_err_t status;
    if (initialized)
    {
        status = esp_netif_sntp_start();
    }
    else
    {
        esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(server.c_str());
        config.wait_for_sync = false;
        config.sync_cb = OnSync;
        status = esp_netif_sntp_init(&config);
        initialized = status == ESP_OK;
    }

    if (status != ESP_OK)
    {
        NET_LOG_ERROR("Could not start SNTP, error %d", (int)status);
    }
}
