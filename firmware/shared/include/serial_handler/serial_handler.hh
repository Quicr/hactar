#pragma once

#include "link_packet_t.hh"
#include "ring_buffer.hh"
#include <atomic>
#include <string>

#ifdef PLATFORM_ESP
#include <mutex>
#endif

class SerialHandler
{
public:
    // Legacy single-byte responses (deprecated)
    static constexpr uint8_t Ack = 0x82;
    static constexpr uint8_t Nack = 0x83;

    // TLV response types (only Ack/Error are generic; data uses typed responses)
    static constexpr uint16_t Response_Ack = 0x8000;
    static constexpr uint16_t Response_Error = 0x8001;

    static constexpr uint8_t END = 0xC0;
    static constexpr uint8_t ESC = 0xDB;
    static constexpr uint8_t ESC_END = 0xDC;
    static constexpr uint8_t ESC_ESC = 0xDD;

    SerialHandler(const uint16_t num_rx_packets,
                  uint8_t& tx_buff,
                  const uint32_t tx_buff_sz,
                  uint8_t& rx_buff,
                  const uint32_t rx_buff_sz,
                  void (*Transmit)(void* self),
                  void* transmit_arg);
    ~SerialHandler();

    link_packet_t* Read();

    void Write(const uint8_t data, const bool end_frame = true);
    void Write(const link_packet_t& packet, const bool end_frame = true);
    void Write(std::span<const uint8_t> data, const bool end_frame = true);
    void Write(const uint8_t* data, const uint16_t size, const bool end_frame = true);

    void ReplyAck();
    void ReplyError();
    void ReplyError(uint16_t type, const char* msg);
    void ReplyNack()
    {
        ReplyError();
    } // Deprecated alias
    void Reply(uint16_t type);
    void Reply(uint16_t type, const std::string& data);
    void Reply(uint16_t type, std::span<const uint8_t> data);

    uint16_t Unread();
    uint16_t Unsent();

    // TODO DELETEME
    uint16_t RxBuffWriteIdx()
    {
        return rx_write_idx;
    }
    uint16_t RxBuffReadIdx()
    {
        return rx_read_idx;
    }

protected:
    inline __attribute__((always_inline)) void WriteToTxBuff(const uint8_t data);
    inline __attribute__((always_inline)) uint8_t ReadFromRxBuff();
    virtual void UpdateUnread(const uint16_t update) = 0;

    void UpdateRx(const uint16_t num_recv);
    bool UpdateTx();
    bool PrepTransmit();
    void StartTransmit();

    link_packet_t* TLVRead();

    link_packet_t* GetReadyPacket();

    void TLVWrite(const uint8_t* data, const uint16_t size);

    RingBuffer<link_packet_t> rx_packets;

    uint8_t* tx_buff;
    uint32_t tx_buff_sz;
    uint8_t* rx_buff;
    uint32_t rx_buff_sz;

    uint16_t tx_write_idx;
    uint16_t tx_read_idx;
    bool tx_free;
    uint16_t unsent;
    uint16_t num_to_send;

    uint16_t rx_write_idx;
    uint16_t rx_read_idx;
    // The receiver adds to this and the reader takes from it, on different tasks or in an
    // interrupt, so the changes have to be atomic or one can be lost.
    std::atomic<uint16_t> unread;
    volatile uint16_t update_cache;

    void (*Transmit)(void* self);
    void* transmit_arg;

    link_packet_t* packet;
    uint32_t bytes_read;
    size_t sync_matched;
    bool escaped;

#ifdef PLATFORM_ESP
    std::mutex write_mux;
#endif
};