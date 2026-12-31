#pragma once

#include <cstdint>

// No tag is used in both CtlToUi and UiToCtl. 0x0080, 0x0081, 0x008F, 0x0090, 0x0042 and 0x0043
// are for the device ID and extra random messages in the link repo.
enum class CtlToUi : uint16_t
{
    Ping = 0x0020,
    CircularPing,
    GetVersion,
    SetVersion,
    GetSframeKey,
    SetSframeKey,
    GetLoopback,
    SetLoopback,
    GetStackInfo,
    RepaintStack,
    GetLogsEnabled,
    SetLogsEnabled,
    ClearStorage,
    GetVolume,
    SetVolume,
    AdjVolume,
    BatteryLevel = 0x003B,
    GetMicPreamp = 0x0082,
    SetAudioTransmitMode = 0x0084,
    SetMicPreamp,
    AdjMicPreamp,
    GetAudioTransmitMode,
    GetAudioReceiveMode,
    SetAudioReceiveMode,
    AudioFrame,
    AudioStart,
    AudioEnd,
    BlasterSend,
    UsbConnected,
};

enum class UiToCtl : uint16_t
{
    Pong = 0x0030,
    CircularPing,
    Version,
    SframeKey,
    Ack,
    Error,
    Loopback,
    Log,
    StackInfo,
    LogsEnabled,
    Volume,
    AudioTransmitMode = 0x003C,
    AudioReceiveMode,
    AudioStart,
    AudioEnd,
    AudioFrame,
    AudioFrameUnprotected,
    MicPreamp = 0x0083,
};

enum class AudioTransmitMode : uint8_t
{
    Net = 0,
    Mgmt,
    Both
};

enum class AudioReceiveMode : uint8_t
{
    None = 0,
    Headphones,
    Ctl,
    Both,
};

enum class UiLoopbackMode : uint8_t
{
    Off = 0,
    Raw,
    Alaw,
    Sframe,
    Count,
};

enum class AudioAdjustDirection : uint8_t
{
    Down = 0,
    Up
};
