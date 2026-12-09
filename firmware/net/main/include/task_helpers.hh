#pragma once

#include "esp_pthread.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "logger.hh"

#include <string>
#include <thread>

namespace task_helpers
{
static void Start_PSRAM_Task(TaskFunction_t function,
                             void* param,
                             const std::string& name,
                             TaskHandle_t& handle,
                             StaticTask_t& buffer,
                             StackType_t** stack,
                             const size_t stack_size,
                             const size_t priority)
{
    *stack = (StackType_t*)heap_caps_malloc(stack_size * sizeof(StackType_t), MALLOC_CAP_SPIRAM);
    if (*stack == NULL)
    {
        NET_LOG_INFO("Failed to allocate stack for %s", name.c_str());
        return;
    }
    handle =
        xTaskCreateStatic(function, name.c_str(), stack_size, param, priority, *stack, &buffer);

    NET_LOG_WARN("Created psram task %s PSRAM left %ld", name.c_str(),
                 heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

static void Start_PSRAM_Thread(void (*function)(void*),
                               void* param,
                               std::thread& thread,
                               const size_t stack_size,
                               const size_t priority)
{
    esp_pthread_cfg_t cfg = esp_pthread_get_default_config();
    cfg.stack_size = stack_size;
    cfg.prio = priority;
    cfg.inherit_cfg = true;
    cfg.stack_alloc_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    ESP_ERROR_CHECK(esp_pthread_set_cfg(&cfg));

    thread = std::thread(function, param);
}
} // namespace task_helpers