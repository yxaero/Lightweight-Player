#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <utility>
#include <vector>
#include <windows.h>

namespace lp::mp4 {
using Bytes = std::span<const uint8_t>;
constexpr size_t maxMoov = 4 * 1024 * 1024, maxBoxes = 4096;
constexpr DWORD unsuitable = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE |
                             FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS;
struct Unsupported {};
inline void require(bool condition) {
    if (!condition)
        throw Unsupported{};
}
struct File {
    HANDLE h;
    explicit File(HANDLE handle) : h(handle) {}
    File(File &&other) noexcept : h(std::exchange(other.h, INVALID_HANDLE_VALUE)) {}
    File(const File &) = delete;
    ~File() {
        if (h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
    }
};
inline uint32_t integer(Bytes bytes, size_t offset, size_t count = 4) {
    require(offset <= bytes.size() && count <= bytes.size() - offset && count <= 4);
    uint32_t value = 0;
    for (size_t i = 0; i < count; ++i)
        value = (value << 8) | bytes[offset + i];
    return value;
}
constexpr uint32_t tag(const char (&s)[5]) {
    return (uint32_t(s[0]) << 24) | (uint32_t(s[1]) << 16) | (uint32_t(s[2]) << 8) | uint32_t(s[3]);
}
struct Box {
    uint32_t type{};
    Bytes body;
};
using Boxes = std::vector<Box>;
struct Reader {
    const std::function<bool()> &cancelled;
    size_t visited{};
    Boxes children(Bytes bytes, size_t offset = 0) {
        require(offset <= bytes.size());
        Boxes boxes;
        while (offset < bytes.size()) {
            require(++visited <= maxBoxes && !cancelled());
            const auto length = integer(bytes, offset), type = integer(bytes, offset + 4);
            require(length >= 8 && length <= bytes.size() - offset);
            boxes.push_back({type, bytes.subspan(offset + 8, length - 8)});
            offset += length;
        }
        return boxes;
    }
};
inline Box one(const Boxes &boxes, uint32_t type, bool required = true) {
    Box found{};
    for (const auto &box : boxes)
        if (box.type == type) {
            require(!found.type);
            found = box;
        }
    require(!required || found.type);
    return found;
}
inline void readAt(HANDLE h, int64_t offset, std::span<uint8_t> bytes) {
    LARGE_INTEGER pos{};
    pos.QuadPart = offset;
    DWORD count{};
    require(SetFilePointerEx(h, pos, nullptr, FILE_BEGIN) &&
            ReadFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) &&
            count == bytes.size());
}
// Only the movie metadata is read. Skip media payload and reject fragmented timelines.
inline std::vector<uint8_t> readMovie(HANDLE h, const std::function<bool()> &cancelled) {
    LARGE_INTEGER size{};
    require(GetFileSizeEx(h, &size) && size.QuadPart > 0);
    std::vector<uint8_t> movie;
    unsigned count = 0;
    for (int64_t at = 0; at < size.QuadPart;) {
        require(++count <= 128 && !cancelled() && size.QuadPart - at >= 8);
        std::array<uint8_t, 8> header{};
        readAt(h, at, header);
        uint64_t len = integer(header, 0), headerSize = 8;
        const auto type = integer(header, 4);
        if (len == 1) {
            require(size.QuadPart - at >= 16);
            readAt(h, at + 8, header);
            len = (uint64_t(integer(header, 0)) << 32) | integer(header, 4);
            headerSize = 16;
        } else if (!len) {
            len = static_cast<uint64_t>(size.QuadPart - at);
        }
        require(len >= headerSize && len <= static_cast<uint64_t>(size.QuadPart - at) && type != tag("moof"));
        if (type == tag("moov")) {
            require(movie.empty() && len > headerSize && len - headerSize <= maxMoov);
            movie.resize(static_cast<size_t>(len - headerSize));
            readAt(h, at + static_cast<int64_t>(headerSize), movie);
        }
        at += static_cast<int64_t>(len);
    }
    require(!movie.empty());
    return movie;
}
} // namespace lp::mp4
