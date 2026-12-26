#ifndef __PACKET_H__
#define __PACKET_H__

#include "constants.hh"
#include "logger.hh"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// TODO change data to be a pointer to a memory location.
struct link_packet_t
{
    static constexpr size_t Sync_Word_Size = 4;
    static constexpr size_t Type_Size = sizeof(uint16_t);
    static constexpr size_t Length_Size = sizeof(uint32_t);
    static constexpr size_t Header_Size = Length_Size + Type_Size;
    static constexpr size_t Crypto_Overhead = 33;
    static constexpr size_t Extra_Padding = 447;
    static constexpr size_t Payload_Size =
        constants::Audio_Phonic_Sz + Crypto_Overhead + Extra_Padding;
    static constexpr size_t Packet_Size = Header_Size + Payload_Size + Sync_Word_Size;
    static constexpr std::array<uint8_t, Sync_Word_Size> Sync_Word = {0x4C, 0x49, 0x4E, 0x4B};

    const std::array<uint8_t, Sync_Word_Size> sync_word = Sync_Word;
    uint16_t type = 0;
    uint32_t length = 0;
    std::array<uint8_t, Payload_Size> payload{0};

    bool is_ready = false;

    static constexpr size_t Writeable_Size = Packet_Size - Sync_Word_Size;

    std::span<uint8_t, Writeable_Size> WriteableData() noexcept
    {
        return std::span<uint8_t, Writeable_Size>{reinterpret_cast<uint8_t*>(this) + Sync_Word_Size,
                                                  Writeable_Size};
    }

    std::span<const uint8_t, Packet_Size> ReadableData() const noexcept
    {
        return std::span<const uint8_t, Packet_Size>{reinterpret_cast<const uint8_t*>(this),
                                                     Packet_Size};
    }

    // Sync word, type and length as sent on the wire. Type and length are big-endian.
    std::array<uint8_t, Sync_Word_Size + Header_Size> WireHeader() const noexcept
    {
        return {sync_word[0],
                sync_word[1],
                sync_word[2],
                sync_word[3],
                static_cast<uint8_t>(type >> 8),
                static_cast<uint8_t>(type),
                static_cast<uint8_t>(length >> 24),
                static_cast<uint8_t>(length >> 16),
                static_cast<uint8_t>(length >> 8),
                static_cast<uint8_t>(length)};
    }

    // Convert type and length in place, after their raw bytes were received into this packet.
    void DecodeWireHeader() noexcept
    {
        const uint8_t* raw = reinterpret_cast<const uint8_t*>(this) + Sync_Word_Size;
        const uint16_t wire_type = static_cast<uint16_t>((raw[0] << 8) | raw[1]);
        const uint32_t wire_length = (static_cast<uint32_t>(raw[2]) << 24)
                                   | (static_cast<uint32_t>(raw[3]) << 16)
                                   | (static_cast<uint32_t>(raw[4]) << 8)
                                   | static_cast<uint32_t>(raw[5]);
        type = wire_type;
        length = wire_length;
    }

    // DO NOTE- This function is not intended to be safe
    void Get(void* data, const uint32_t num_bytes, const uint32_t payload_offset)
    {
        if (payload_offset + num_bytes > length)
        {
            return;
        }

        uint8_t* storage = (uint8_t*)data;
        for (uint32_t i = 0; i < num_bytes; ++i)
        {
            storage[i] |= payload[payload_offset + i];
        }
    }

    void Dump()
    {
        Logger::Log(Logger::Level::Info, "Dumping packet");
        Logger::Log(Logger::Level::Raw, "type %d", type);
        Logger::Log(Logger::Level::Raw, "len %d", length);
        for (int i = 0; i < length; i++)
        {
            Logger::Log(Logger::Level::Raw, "%d", (int)payload[i]);
        }
    }
} __attribute__((packed));
#endif
