#include "ui_link_handler.hh"
#include "net.hh"
#include "net_mgmt_link.h"
#include "ui_moq_messages.hh"
#include "ui_net_link.hh"
#include <quicr/track_name.h>
#include <algorithm>

static void HandleMoqSetupChannel(MoqContext& moq_context, std::span<const uint8_t> value)
{
    const auto message = ui_moq::DecodeSetupChannel(value);
    if (!message)
    {
        NET_LOG_ERROR("Got invalid MoqSetupChannel, length %d", (int)value.size());
        return;
    }

    // The logger can not take lines of more than MAX_LOG_LENGTH, so limit the name.
    static constexpr size_t Max_Track_Text = 208;
    static_assert(Max_Track_Text + 48 <= MAX_LOG_LENGTH);
    NET_LOG_INFO("MoqSetupChannel channel %d track %s", (int)message->channel_id,
                 ui_moq::TrackToString(*message, Max_Track_Text).c_str());

    // TODO support SubscribeTracks. Publish and Subscribe are not treated differently yet.
    if (message->channel_type == ui_moq::ChannelType::SubscribeTracks)
    {
        NET_LOG_ERROR("Channel %d: subscribe tracks is not supported", (int)message->channel_id);
        return;
    }

    quicr::FullTrackName full_track_name;
    full_track_name.name_space =
        quicr::TrackNamespace(std::span<const std::span<const uint8_t>>(message->track_namespace));
    full_track_name.name.assign(message->track_name.begin(), message->track_name.end());
    moq_context.SetupChannel(message->channel_id, full_track_name);
}

static void HandleMoqPublishObject(MoqContext& moq_context, std::span<const uint8_t> value)
{
    const auto message = ui_moq::DecodePublishObject(value);
    if (!message)
    {
        NET_LOG_ERROR("Got invalid MoqPublishObject, length %d", (int)value.size());
        return;
    }

    // Only log the start of the payload, to keep the line short.
    static constexpr size_t Max_Logged_Payload = 16;
    const auto& payload = message->payload;
    NET_LOG_INFO(
        "MoqPublishObject channel %d group %llu object %llu payload length %d starts %s",
        (int)message->id.channel_id, (unsigned long long)message->id.group_id,
        (unsigned long long)message->id.object_id, (int)payload.size(),
        Logger::to_hex(payload.data(), std::min(payload.size(), Max_Logged_Payload)).c_str());

    moq_context.PublishObject(message->id.channel_id, message->id.group_id, message->id.object_id,
                              payload);
}

static void
HandleMoqGetObject(const MoqContext& moq_context, Serial& ui_layer, std::span<const uint8_t> value)
{
    const auto id = ui_moq::DecodeGetObject(value);
    if (!id)
    {
        NET_LOG_ERROR("Got invalid MoqGetObject, length %d", (int)value.size());
        return;
    }

    NET_LOG_INFO("MoqGetObject channel %d group %llu object %llu", (int)id->channel_id,
                 (unsigned long long)id->group_id, (unsigned long long)id->object_id);

    // There is no message for an object that is not available, so UI gets no reply then
    const auto payload = moq_context.GetPayload(*id);
    if (!payload)
    {
        NET_LOG_WARN("The object is not in the cache");
        return;
    }

    if (const auto object = ui_moq::EncodeObject(*id, *payload))
    {
        ui_layer.Reply(static_cast<uint16_t>(ui_net_link::NetToUi::MoqObject), *object);
    }
}

UiLinkHandler::UiLinkHandler(Serial& ui_layer,
                             Serial& mgmt_layer,
                             MoqContext& moq_context,
                             const Runtime& runtime,
                             const Diagnostics& diagnostics) :
    ui_layer(ui_layer),
    mgmt_layer(mgmt_layer),
    moq_context(moq_context),
    runtime(runtime),
    diagnostics(diagnostics),
    read_handle(nullptr),
    read_buffer(),
    read_stack(),
    read_semaphore(nullptr),
    read_running(false)
{
}

UiLinkHandler::~UiLinkHandler()
{
    read_running = false;

    if (read_handle)
    {
        // Tell the task to wake up so it can be stopped
        xTaskNotifyGive(read_handle);
        xSemaphoreTake(read_semaphore, portMAX_DELAY);
        read_handle = nullptr;
    }

    if (read_semaphore)
    {
        vSemaphoreDelete(read_semaphore);
        read_semaphore = nullptr;
    }

    if (read_stack)
    {
        heap_caps_free(read_stack);
        read_stack = nullptr;
    }
}

void UiLinkHandler::Begin()
{
    CreateLinkPacketTask();
    ui_layer.BeginEventTask(read_handle);
}

void UiLinkHandler::CreateLinkPacketTask()
{
    NET_LOG_INFO("Creating ui link packet task");

    read_semaphore = xSemaphoreCreateBinary();
    if (read_semaphore == NULL)
    {
        esp_system_abort("Failed to allocate semaphore for mgmt link packet handler");
        return;
    }

    read_stack =
        (StackType_t*)heap_caps_malloc(Stack_Size * sizeof(StackType_t), MALLOC_CAP_INTERNAL);
    if (read_stack == NULL)
    {
        esp_system_abort("Failed to allocate stack for mgmt link packet handler");
        return;
    }

    read_running = true;
    read_handle = xTaskCreateStatic(LinkPacketTask, "mgmt link packet handler", Stack_Size, this,
                                    10, read_stack, &read_buffer);

    NET_LOG_INFO("Created mgmt link packet handler Internal RAM left %ld",
                 heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

void UiLinkHandler::LinkPacketTask(void* arg)
{
    UiLinkHandler* handler = static_cast<UiLinkHandler*>(arg);

    NET_LOG_INFO("Start ui link packet task");
    while (handler->read_running)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        while (auto packet = handler->ui_layer.Read())
        {
            // A length close to the largest uint32_t gets past the check in Read
            if (packet->length > packet->payload.size())
            {
                NET_LOG_ERROR("Got packet type %d with bad length", (int)packet->type);
                continue;
            }

            if (packet->type == static_cast<uint16_t>(ui_net_link::UiToNet::CircularPing))
            {
                // Forward to MGMT for circular path: MGMT -> UI -> NET -> MGMT
                handler->mgmt_layer.Reply(
                    static_cast<uint16_t>(NetToCtl::CircularPing),
                    std::span<const uint8_t>(packet->payload.data(), packet->length));
                continue;
            }

            if (packet->type == static_cast<uint16_t>(ui_net_link::UiToNet::MoqSetupChannel))
            {
                HandleMoqSetupChannel(handler->moq_context,
                                      {packet->payload.data(), packet->length});
                continue;
            }

            if (packet->type == static_cast<uint16_t>(ui_net_link::UiToNet::MoqPublishObject))
            {
                HandleMoqPublishObject(handler->moq_context,
                                       {packet->payload.data(), packet->length});
                continue;
            }

            if (packet->type == static_cast<uint16_t>(ui_net_link::UiToNet::MoqGetObject))
            {
                HandleMoqGetObject(handler->moq_context, handler->ui_layer,
                                   {packet->payload.data(), packet->length});
                continue;
            }

            if (packet->type != static_cast<uint16_t>(ui_net_link::UiToNet::AudioFrame))
            {
                NET_LOG_ERROR("Got unexpected packet type %d", (int)packet->type);
                continue;
            }

            if (packet->length < 1)
            {
                NET_LOG_ERROR("Got audio frame without channel id");
                continue;
            }

            switch (handler->diagnostics.loopback)
            {
            case NetLoopbackMode::Raw:
            {
                packet->type = static_cast<uint16_t>(ui_net_link::NetToUi::AudioFrame);
                handler->ui_layer.Write(*packet);
                break;
            }
            case NetLoopbackMode::MiddleMan:
            {
                // TODO
                break;
            }
            case NetLoopbackMode::Off:
                [[fallthrough]];
            case NetLoopbackMode::Moq:
            {
                const uint8_t channel_id = packet->payload[0];
                const uint32_t length = packet->length - 1;
                handler->moq_context.PushAudioFrame(channel_id, packet->payload.data() + 1, length,
                                                    handler->runtime.curr_audio_isr_time);

                break;
            }
            default:
            {
                NET_LOG_ERROR("LinkPacketTask: Error, unhandled NetLoopbackMode %d",
                              (int)handler->diagnostics.loopback);
                break;
            }
            };
        }
    }
}
