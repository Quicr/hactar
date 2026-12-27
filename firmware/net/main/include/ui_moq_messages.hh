#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Decoders for the values of the MoQ messages from UI. All integers are big-endian.
// The spans in the decoded messages point into the received packet.
namespace ui_moq
{

// Limit from MOQT. UI has a lower limit of its own.
static constexpr size_t Max_Namespace_Fields = 32;

// UiToNet::MoqSetupChannel. After this, channel_id is shorthand for the full track name.
//   channel id (2), number of track namespace fields (1),
//   for each field: length (2) and bytes, track name: length (2) and bytes
struct SetupChannel
{
    uint16_t channel_id;
    std::vector<std::span<const uint8_t>> track_namespace;
    std::span<const uint8_t> track_name;
};

// UiToNet::MoqPublishObject
//   channel id (2), group id (8), object id (8), payload (the rest)
struct PublishObject
{
    uint16_t channel_id;
    uint64_t group_id;
    uint64_t object_id;
    std::span<const uint8_t> payload;
};

// Takes things from the front of a buffer, and fails instead of reading past its end.
class Reader
{
public:
    explicit Reader(std::span<const uint8_t> data) :
        data(data)
    {
    }

    std::optional<std::span<const uint8_t>> Bytes(const size_t size)
    {
        if (size > data.size())
        {
            return std::nullopt;
        }
        const auto bytes = data.first(size);
        data = data.subspan(size);
        return bytes;
    }

    template <typename T>
    std::optional<T> Integer()
    {
        const auto bytes = Bytes(sizeof(T));
        if (!bytes)
        {
            return std::nullopt;
        }
        uint64_t value = 0;
        for (const uint8_t byte : *bytes)
        {
            value = (value << 8) | byte;
        }
        return static_cast<T>(value);
    }

    // A 2 byte length and then that many bytes. MOQT does not allow these to be empty.
    std::optional<std::span<const uint8_t>> Name()
    {
        const auto size = Integer<uint16_t>();
        if (!size || *size == 0)
        {
            return std::nullopt;
        }
        return Bytes(*size);
    }

    std::span<const uint8_t> Rest() const
    {
        return data;
    }

private:
    std::span<const uint8_t> data;
};

// Returns nullopt if the value is not a valid message.
inline std::optional<SetupChannel> DecodeSetupChannel(std::span<const uint8_t> value)
{
    Reader reader(value);
    const auto channel_id = reader.Integer<uint16_t>();
    const auto num_fields = reader.Integer<uint8_t>();
    if (!channel_id || !num_fields || *num_fields > Max_Namespace_Fields)
    {
        return std::nullopt;
    }

    SetupChannel message{*channel_id, {}, {}};
    for (size_t i = 0; i < *num_fields; ++i)
    {
        const auto field = reader.Name();
        if (!field)
        {
            return std::nullopt;
        }
        message.track_namespace.push_back(*field);
    }

    const auto track_name = reader.Name();
    if (!track_name || !reader.Rest().empty())
    {
        return std::nullopt;
    }
    message.track_name = *track_name;
    return message;
}

// Returns nullopt if the value is not a valid message.
inline std::optional<PublishObject> DecodePublishObject(std::span<const uint8_t> value)
{
    Reader reader(value);
    const auto channel_id = reader.Integer<uint16_t>();
    const auto group_id = reader.Integer<uint64_t>();
    const auto object_id = reader.Integer<uint64_t>();
    if (!channel_id || !group_id || !object_id)
    {
        return std::nullopt;
    }
    return PublishObject{*channel_id, *group_id, *object_id, reader.Rest()};
}

// The full track name as text, in the form MOQT suggests for logs: fields separated by -,
// then -- and the track name, with bytes other than letters, digits and _ as . and 2 hex digits.
// Names longer than max_size are cut off and end with "...".
inline std::string TrackToString(const SetupChannel& message, const size_t max_size)
{
    static constexpr char Hex[] = "0123456789abcdef";

    std::string text;
    const auto append = [&text](std::span<const uint8_t> bytes) {
        for (const uint8_t byte : bytes)
        {
            if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z')
                || (byte >= '0' && byte <= '9') || byte == '_')
            {
                text += static_cast<char>(byte);
            }
            else
            {
                text += '.';
                text += Hex[byte >> 4];
                text += Hex[byte & 0x0F];
            }
        }
    };

    for (size_t i = 0; i < message.track_namespace.size(); ++i)
    {
        if (i > 0)
        {
            text += '-';
        }
        append(message.track_namespace[i]);
    }
    text += "--";
    append(message.track_name);

    if (text.size() > max_size)
    {
        text.resize(max_size);
        text += "...";
    }
    return text;
}

} // namespace ui_moq
