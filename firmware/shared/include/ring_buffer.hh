#pragma once

#include <stdint.h>

#include <cstddef>
#include <utility>

#define DEFAULT_BUFFER_SIZE 32

template <typename T>
class RingBuffer
{
public:
    // TODO constructor that takes a bucket space of type T
    RingBuffer(const uint16_t size = DEFAULT_BUFFER_SIZE) :
        size(size),
        read_idx(0),
        write_idx(0),
        unread(0),
        buffer(nullptr)
    {
        // Don't allow a zero for buffer size
        if (this->size == 0)
        {
            this->size = 1;
        }

        buffer = new T[this->size]{};
    }

    ~RingBuffer()
    {
        delete[] buffer;
    }

    T& Write() noexcept
    {
        if (write_idx >= size)
        {
            write_idx = 0;
        }

        T& out = buffer[write_idx++];

        IncrementUnread();

        return out;
    }

    void Write(T d_in) noexcept
    {
        buffer[write_idx++] = std::move(d_in);

        if (write_idx >= size)
        {
            write_idx = 0;
        }

        IncrementUnread();
    }

    void Write(const T* input, const uint16_t count)
    {
        size_t input_off = 0;

        // Buffer is nearly full so we need to wrap around to the front
        if (write_idx + count >= size)
        {
            const uint16_t write_space = size - write_idx;
            const uint16_t remaining = write_space < count ? write_space : count;

            while (input_off < remaining)
            {
                buffer[write_idx++] = std::move(input[input_off++]);
            }

            write_idx = 0;
        }

        for (uint16_t i = input_off; i < count; ++i)
        {
            buffer[write_idx++] = std::move(input[i]);
        }

        unread += count;
        if (unread >= size)
        {
            unread = size;
        }
    }

    T* BorrowWrite()
    {
        return &buffer[write_idx];
    }

    void AdvWrite(uint16_t amt = 1)
    {
        write_idx = (static_cast<uint32_t>(write_idx) + amt) % size;

        const uint32_t total = static_cast<uint32_t>(unread) + amt;
        unread = total > size ? size : static_cast<uint16_t>(total);
    }

    T Take() noexcept
    {
        T d_out = std::move(buffer[read_idx++]);

        if (read_idx >= size)
        {
            read_idx = 0;
        }

        DecrementUnread();
        return d_out;
    }

    T& Read() noexcept
    {
        T& d_out = buffer[read_idx++];

        if (read_idx >= size)
        {
            read_idx = 0;
        }

        DecrementUnread();

        return d_out;
    }

    T* ReadPtr(const uint16_t adv) noexcept
    {
        if (read_idx >= size)
        {
            read_idx = 0;
        }

        DecrementUnread();

        uint16_t tmp_read = read_idx;
        read_idx += adv;

        return buffer + tmp_read;
    }

    void Read(T& d_out, bool& is_end)
    {
        d_out = buffer[read_idx++];

        if (read_idx >= size)
        {
            read_idx = 0;
        }

        DecrementUnread();

        is_end = read_idx == write_idx;
    }

    const T& Peek() const
    {
        return buffer[read_idx];
    }

    uint16_t Unread() const
    {
        return unread;
    }

    bool IsFull() const
    {
        return size == unread;
    }

    T* Buffer()
    {
        return buffer;
    }

    uint16_t WriteIdx() const
    {
        return write_idx;
    }

    inline uint16_t Size() const
    {
        return size;
    }

private:
    inline void IncrementUnread()
    {
        ++unread;
        if (unread >= size)
        {
            unread = size;
        }
    }

    inline void DecrementUnread()
    {
        if (unread == 0)
        {
            return;
        }
        --unread;
    }

    uint16_t size;
    uint16_t read_idx;  // start
    uint16_t write_idx; // end
    uint16_t unread;
    T* buffer;
    bool busy;
};
