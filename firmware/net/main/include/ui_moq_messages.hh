#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Decoders for the values of the MoQ messages from UI, and encoders for the values of the
// ones to UI. All integers are big-endian.
// The spans in the decoded messages point into the received packet.
// To send an encoded value, pass it to ui_layer.Reply with the type of the message.
namespace ui_moq
{

// Limit for a whole message, including the 10 bytes of sync word, type and length.
static constexpr size_t Max_Message_Size = 255;
static constexpr size_t Max_Value_Size = Max_Message_Size - 10;

// Limit for the payload of an object.
static constexpr size_t Max_Payload_Size = 200;

// Limit from MOQT. UI has a lower limit of its own.
static constexpr size_t Max_Namespace_Fields = 32;

// UiToNet::MoqSetupChannel. After this, channel_id is shorthand for the full track name.
// NET publishes or subscribes to the track, as the channel type says, and sends a
// MoqChannelStatus each time the state changes.
//   channel id (2), channel type (1), number of track namespace fields (1),
//   for each field: length (2) and bytes, track name: length (2) and bytes
// The track name is empty for SubscribeTracks, and not empty for the other types.
// For SubscribeTracks the namespace is a prefix, and the channel gets the objects of every track
// with a namespace that starts with it. The messages about objects do not say which track it was.
enum class ChannelType : uint8_t
{
    Publish = 0,
    Subscribe = 1,
    SubscribeTracks = 2,
};

struct SetupChannel
{
    uint16_t channel_id;
    ChannelType channel_type;
    std::vector<std::span<const uint8_t>> track_namespace;
    std::span<const uint8_t> track_name;
};

// Which object a message is about.
//   channel id (2), group id (8), object id (8)
struct ObjectId
{
    uint16_t channel_id;
    uint64_t group_id;
    uint64_t object_id;

    auto operator<=>(const ObjectId&) const = default;
};

// UiToNet::MoqPublishObject
//   object id as above, payload (the rest)
struct PublishObject
{
    ObjectId id;
    std::span<const uint8_t> payload;
};

// The state in NetToUi::MoqChannelStatus.
enum class ChannelState : uint8_t
{
    Unused = 0,
    Pending = 1,
    Ready = 2,
    Error = 3,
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
    if (value.size() > Max_Value_Size)
    {
        return std::nullopt;
    }

    Reader reader(value);
    const auto channel_id = reader.Integer<uint16_t>();
    const auto channel_type = reader.Integer<uint8_t>();
    const auto num_fields = reader.Integer<uint8_t>();
    if (!channel_id || !channel_type
        || *channel_type > static_cast<uint8_t>(ChannelType::SubscribeTracks) || !num_fields
        || *num_fields > Max_Namespace_Fields)
    {
        return std::nullopt;
    }

    SetupChannel message{*channel_id, static_cast<ChannelType>(*channel_type), {}, {}};
    for (size_t i = 0; i < *num_fields; ++i)
    {
        const auto field = reader.Name();
        if (!field)
        {
            return std::nullopt;
        }
        message.track_namespace.push_back(*field);
    }

    const auto name_size = reader.Integer<uint16_t>();
    if (!name_size
        || (*name_size == 0) != (message.channel_type == ChannelType::SubscribeTracks))
    {
        return std::nullopt;
    }
    const auto track_name = reader.Bytes(*name_size);
    if (!track_name || !reader.Rest().empty())
    {
        return std::nullopt;
    }
    message.track_name = *track_name;
    return message;
}

inline std::optional<ObjectId> ReadObjectId(Reader& reader)
{
    const auto channel_id = reader.Integer<uint16_t>();
    const auto group_id = reader.Integer<uint64_t>();
    const auto object_id = reader.Integer<uint64_t>();
    if (!channel_id || !group_id || !object_id)
    {
        return std::nullopt;
    }
    return ObjectId{*channel_id, *group_id, *object_id};
}

// Returns nullopt if the value is not a valid message.
inline std::optional<PublishObject> DecodePublishObject(std::span<const uint8_t> value)
{
    Reader reader(value);
    const auto id = ReadObjectId(reader);
    if (!id || reader.Rest().size() > Max_Payload_Size)
    {
        return std::nullopt;
    }
    return PublishObject{*id, reader.Rest()};
}

// UiToNet::MoqGetObject, which is just an object id.
// Returns nullopt if the value is not a valid message.
inline std::optional<ObjectId> DecodeGetObject(std::span<const uint8_t> value)
{
    Reader reader(value);
    const auto id = ReadObjectId(reader);
    if (!id || !reader.Rest().empty())
    {
        return std::nullopt;
    }
    return id;
}

template <typename T>
void AppendInteger(std::vector<uint8_t>& out, const T value)
{
    for (size_t i = sizeof(T); i > 0; --i)
    {
        out.push_back(static_cast<uint8_t>(value >> (8 * (i - 1))));
    }
}

// NetToUi::MoqChannelStatus
//   channel id (2), state (1)
inline std::vector<uint8_t> EncodeChannelStatus(const uint16_t channel_id, const ChannelState state)
{
    std::vector<uint8_t> value;
    AppendInteger(value, channel_id);
    value.push_back(static_cast<uint8_t>(state));
    return value;
}

// NetToUi::MoqGotObject, which is just an object id.
inline std::vector<uint8_t> EncodeGotObject(const ObjectId& id)
{
    std::vector<uint8_t> value;
    AppendInteger(value, id.channel_id);
    AppendInteger(value, id.group_id);
    AppendInteger(value, id.object_id);
    return value;
}

// NetToUi::MoqObject
//   object id as above, payload (the rest)
// Returns nullopt if the payload is too long, as objects from a relay can have any size.
inline std::optional<std::vector<uint8_t>> EncodeObject(const ObjectId& id,
                                                        std::span<const uint8_t> payload)
{
    if (payload.size() > Max_Payload_Size)
    {
        return std::nullopt;
    }
    auto value = EncodeGotObject(id);
    value.insert(value.end(), payload.begin(), payload.end());
    return value;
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
