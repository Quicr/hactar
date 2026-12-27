#include "moq_object_cache.hh"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <utility>

using namespace moq;

// The extensions as bytes: the number of types, and for each type its id, the number of values, and
// the size and bytes of each value. This is empty if there are no extensions at all.
static std::vector<uint8_t> EncodeExtensions(const std::optional<quicr::Extensions>& extensions)
{
    std::vector<uint8_t> bytes;
    if (!extensions)
    {
        return bytes;
    }

    const auto add = [&bytes](const auto number) {
        const auto* data = reinterpret_cast<const uint8_t*>(&number);
        bytes.insert(bytes.end(), data, data + sizeof(number));
    };
    add(static_cast<uint32_t>(extensions->size()));
    for (const auto& [type, values] : *extensions)
    {
        add(type);
        add(static_cast<uint32_t>(values.size()));
        for (const auto& value : values)
        {
            add(static_cast<uint32_t>(value.size()));
            bytes.insert(bytes.end(), value.begin(), value.end());
        }
    }
    return bytes;
}

// The size of what EncodeExtensions makes.
static size_t EncodedSize(const std::optional<quicr::Extensions>& extensions)
{
    if (!extensions)
    {
        return 0;
    }

    size_t size = sizeof(uint32_t);
    for (const auto& [type, values] : *extensions)
    {
        size += sizeof(type) + sizeof(uint32_t);
        for (const auto& value : values)
        {
            size += sizeof(uint32_t) + value.size();
        }
    }
    return size;
}

// This is only for what EncodeExtensions made, so it does not check the sizes.
static std::optional<quicr::Extensions> DecodeExtensions(std::span<const uint8_t> bytes)
{
    if (bytes.empty())
    {
        return std::nullopt;
    }

    const auto take = [&bytes]<typename T>(T number) {
        std::memcpy(&number, bytes.data(), sizeof(number));
        bytes = bytes.subspan(sizeof(number));
        return number;
    };
    quicr::Extensions extensions;
    for (auto num_types = take(uint32_t{}); num_types > 0; --num_types)
    {
        auto& values = extensions[take(uint64_t{})];
        for (auto num_values = take(uint32_t{}); num_values > 0; --num_values)
        {
            const auto size = take(uint32_t{});
            const auto value = bytes.first(size);
            values.emplace_back(value.begin(), value.end());
            bytes = bytes.subspan(size);
        }
    }
    return extensions;
}

ObjectCache::ObjectCache() :
    ObjectCache(Config{})
{
}

ObjectCache::ObjectCache(const Config& config) :
    max_objects(config.max_objects),
    ring_size(config.max_objects > config.max_bytes / Map_Entry_Size
                  ? 0
                  : config.max_bytes - config.max_objects * Map_Entry_Size),
    ring(std::make_unique<uint8_t[]>(ring_size)),
    begin(0),
    end(0)
{
}

bool ObjectCache::Fits(const quicr::ObjectHeaders& headers, std::span<const uint8_t> payload) const
{
    const size_t size = Header_Size + EncodedSize(headers.extensions)
                      + EncodedSize(headers.immutable_extensions) + payload.size();
    return max_objects > 0 && size <= ring_size;
}

bool ObjectCache::Put(const uint16_t channel_id,
                      const quicr::ObjectHeaders& headers,
                      std::span<const uint8_t> payload)
{
    const auto extensions = EncodeExtensions(headers.extensions);
    const auto immutable_extensions = EncodeExtensions(headers.immutable_extensions);
    const Header header{
        .id = {channel_id, headers.group_id, headers.object_id},
        .subgroup_id = headers.subgroup_id,
        .payload_length = headers.payload_length,
        .payload_size = static_cast<uint32_t>(payload.size()),
        .extensions_size = static_cast<uint32_t>(extensions.size()),
        .immutable_extensions_size = static_cast<uint32_t>(immutable_extensions.size()),
        .status = headers.status,
        .priority = headers.priority,
        .ttl = headers.ttl,
        .track_mode = headers.track_mode,
    };
    const size_t size = header.Size();

    assert(max_objects > 0 && "max objects must be greater than zero");
    assert(ring_size >= Header_Size && "ring size too small");
    assert(size <= ring_size && "object too large");

    std::lock_guard lock(mutex);
    // An object that is replaced stays in the ring until it is the oldest, but can not be found
    positions.erase(header.id);
    while (positions.size() >= max_objects || end - begin > ring_size - size)
    {
        RemoveOldest();
    }

    positions.emplace(header.id, end);
    uint64_t position = end;
    Write(position, &header, Header_Size);
    position += Header_Size;
    Write(position, extensions.data(), extensions.size());
    position += extensions.size();
    Write(position, immutable_extensions.data(), immutable_extensions.size());
    position += immutable_extensions.size();
    Write(position, payload.data(), payload.size());
    end += size;
    return true;
}

std::optional<ObjectCache::Object> ObjectCache::Get(const ui_moq::ObjectId& id) const
{
    Header header;
    std::vector<uint8_t> extensions;
    std::vector<uint8_t> immutable_extensions;
    std::vector<uint8_t> payload;
    {
        std::lock_guard lock(mutex);
        const auto it = positions.find(id);
        if (it == positions.end())
        {
            return std::nullopt;
        }

        uint64_t position = it->second;
        Read(position, &header, Header_Size);
        position += Header_Size;
        extensions.resize(header.extensions_size);
        Read(position, extensions.data(), extensions.size());
        position += extensions.size();
        immutable_extensions.resize(header.immutable_extensions_size);
        Read(position, immutable_extensions.data(), immutable_extensions.size());
        position += immutable_extensions.size();
        payload.resize(header.payload_size);
        Read(position, payload.data(), payload.size());
    }

    return Object{
        .headers =
            {
                .group_id = header.id.group_id,
                .object_id = header.id.object_id,
                .subgroup_id = header.subgroup_id,
                .payload_length = header.payload_length,
                .status = header.status,
                .priority = header.priority,
                .ttl = header.ttl,
                .track_mode = header.track_mode,
                .extensions = DecodeExtensions(extensions),
                .immutable_extensions = DecodeExtensions(immutable_extensions),
            },
        .payload = std::move(payload),
    };
}

void ObjectCache::Clear()
{
    std::lock_guard lock(mutex);
    positions.clear();
    begin = end;
}

size_t ObjectCache::NumObjects() const
{
    std::lock_guard lock(mutex);
    return positions.size();
}

size_t ObjectCache::NumBytes() const
{
    std::lock_guard lock(mutex);
    return static_cast<size_t>(end - begin) + positions.size() * Map_Entry_Size;
}

size_t ObjectCache::Header::Size() const
{
    return sizeof(Header) + extensions_size + immutable_extensions_size + payload_size;
}

void ObjectCache::RemoveOldest()
{
    Header header;
    Read(begin, &header, Header_Size);
    // If this object was replaced then the map has the position of the new one
    const auto it = positions.find(header.id);
    if (it != positions.end() && it->second == begin)
    {
        positions.erase(it);
    }
    begin += header.Size();
}

void ObjectCache::Write(const uint64_t position, const void* data, const size_t size)
{
    if (size == 0)
    {
        return;
    }
    const auto* bytes = static_cast<const uint8_t*>(data);
    const size_t offset = position % ring_size;
    const size_t first = std::min(size, ring_size - offset);
    std::memcpy(ring.get() + offset, bytes, first);
    std::memcpy(ring.get(), bytes + first, size - first);
}

void ObjectCache::Read(const uint64_t position, void* data, const size_t size) const
{
    if (size == 0)
    {
        return;
    }
    auto* bytes = static_cast<uint8_t*>(data);
    const size_t offset = position % ring_size;
    const size_t first = std::min(size, ring_size - offset);
    std::memcpy(bytes, ring.get() + offset, first);
    std::memcpy(bytes + first, ring.get(), size - first);
}
