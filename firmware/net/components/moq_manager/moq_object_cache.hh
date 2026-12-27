#ifndef __MOQ_OBJECT_CACHE__
#define __MOQ_OBJECT_CACHE__

#include "ui_moq_messages.hh"
#if HACTAR_LEGACY_LIBQUICR
#include <quicr/object.h>
#else
#include <quicr/messages/object.h>
#endif
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <type_traits>
#include <vector>

namespace moq
{

// Keeps the MoQ objects that were added most recently. The oldest ones are removed when there are
// too many objects, or when they use too much memory. This can be used from any thread.
class ObjectCache
{
public:
    struct Config
    {
        size_t max_objects = 100;
        // This is for everything: the payloads, the headers with their extensions, and the map.
        size_t max_bytes = 32 * 1024;
    };

    struct Object
    {
        quicr::ObjectHeaders headers;
        std::vector<uint8_t> payload;
    };

    ObjectCache();
    explicit ObjectCache(const Config& config);

    // Whether Put can take this object. Check this for objects that come from a relay, as those can
    // have any size.
    bool Fits(const quicr::ObjectHeaders& headers, std::span<const uint8_t> payload) const;

    // Adds an object as the most recent one, and replaces any object with the same ids. The group
    // and object ids are the ones in the headers. Asserts that the object fits in an empty cache.
    bool
    Put(uint16_t channel_id, const quicr::ObjectHeaders& headers, std::span<const uint8_t> payload);

    // Returns a copy of the object, or nullopt if it is not in the cache.
    std::optional<Object> Get(const ui_moq::ObjectId& id) const;

    void Clear();

    size_t NumObjects() const;
    // The memory in use, which is never more than max_bytes. An object that was replaced uses
    // memory until all the objects that are older than it are removed.
    size_t NumBytes() const;

private:
    // This is in front of each object in the ring. After it are the extensions, the immutable
    // extensions and the payload. It has all of quicr::ObjectHeaders, but not as that type, as the
    // extensions would then use memory outside of the ring.
    struct Header
    {
        size_t Size() const;

        ui_moq::ObjectId id;
        uint64_t subgroup_id;
        uint64_t payload_length;
        uint32_t payload_size;
        // These are 0 if there are none
        uint32_t extensions_size;
        uint32_t immutable_extensions_size;
        quicr::ObjectStatus status;
        std::optional<uint8_t> priority;
        std::optional<uint16_t> ttl;
        std::optional<quicr::TrackMode> track_mode;
    };
    static_assert(std::is_trivially_copyable_v<Header>);

    // Positions only go up, and the place in the ring is the position modulo the ring size. So the
    // position of an object does not change while it is in the cache.
    using Map = std::map<ui_moq::ObjectId, uint64_t>;

public:
    // The memory used for each object in addition to its payload and extensions.
    static constexpr size_t Header_Size = sizeof(Header);
    // An estimate, as this depends on the library: the entry, the color and three pointers of the
    // tree, and what the heap adds.
    static constexpr size_t Map_Entry_Size = sizeof(Map::value_type) + 6 * sizeof(void*);

private:
    // These need the mutex to be locked
    void RemoveOldest();
    void Write(uint64_t position, const void* data, size_t size);
    void Read(uint64_t position, void* data, size_t size) const;

    const size_t max_objects;
    // What is left of max_bytes when the map has max_objects entries
    const size_t ring_size;

    mutable std::mutex mutex;
    // Allocated once. ESP-IDF puts this in PSRAM if it is more than
    // CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL.
    const std::unique_ptr<uint8_t[]> ring;
    // The objects from oldest to newest are between these positions, without gaps
    uint64_t begin;
    uint64_t end;
    Map positions;
};

} // namespace moq

#endif
