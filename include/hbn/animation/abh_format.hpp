#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <vector>

// .abh v1 container shared by the offline compressor and AnimationClip::decode.
// Layout is little-endian and fixed at 60 bytes:
//   magic[4] "HBAH", u16 version, u16 flags, u64 sourceHash, u64 sourceBytes,
//   u64 payloadBytes, u64 originalKeys, u64 reducedKeys, u32 epsilonBits,
//   u64 payloadHash.
// Flag bit 0 marks a chunked payload: u32 count, u32 reserved, then count
// entries of (u64 offset, u64 size) relative to the chunk data start.
namespace hbn::animation::abh {

inline constexpr std::size_t kHeaderSize = 60;
inline constexpr std::size_t kChunkTableSize = 8;
inline constexpr std::size_t kChunkEntrySize = 16;
inline constexpr std::uint32_t kMagic = 0x48414248u; // "HBAH" little-endian
inline constexpr std::uint16_t kVersion = 1;
inline constexpr std::uint16_t kFlagChunkedPayload = 1u << 0;

struct Header {
    std::uint16_t flags = 0;
    std::uint64_t sourceHash = 0;
    std::uint64_t sourceBytes = 0;
    std::uint64_t payloadBytes = 0;
    std::uint64_t originalKeys = 0;
    std::uint64_t reducedKeys = 0;
    float epsilon = 0.0f;
    std::uint64_t payloadHash = 0;
};

inline bool hasMagic(std::span<const std::byte> bytes) noexcept {
    if (bytes.size() < 4)
        return false;
    return static_cast<std::uint8_t>(bytes[0]) == 0x48u &&
           static_cast<std::uint8_t>(bytes[1]) == 0x42u &&
           static_cast<std::uint8_t>(bytes[2]) == 0x41u &&
           static_cast<std::uint8_t>(bytes[3]) == 0x48u;
}

inline std::uint64_t hashBytes(std::span<const std::byte> bytes) noexcept {
    std::uint64_t value = 14695981039346656037ull;
    for (const std::byte byte : bytes) {
        value ^= static_cast<std::uint8_t>(byte);
        value *= 1099511628211ull;
    }
    return value;
}

namespace detail {

inline void storeU16(std::byte* output, std::uint16_t value) noexcept {
    output[0] = static_cast<std::byte>(value & 0xffu);
    output[1] = static_cast<std::byte>((value >> 8) & 0xffu);
}

inline void storeU32(std::byte* output, std::uint32_t value) noexcept {
    for (int index = 0; index < 4; ++index) {
        output[index] = static_cast<std::byte>((value >> (index * 8)) & 0xffu);
    }
}

inline void storeU64(std::byte* output, std::uint64_t value) noexcept {
    for (int index = 0; index < 8; ++index) {
        output[index] = static_cast<std::byte>((value >> (index * 8)) & 0xffu);
    }
}

inline std::uint16_t loadU16(const std::byte* input) noexcept {
    return static_cast<std::uint16_t>(static_cast<std::uint8_t>(input[0])) |
           static_cast<std::uint16_t>(static_cast<std::uint8_t>(input[1]) << 8);
}

inline std::uint32_t loadU32(const std::byte* input) noexcept {
    return static_cast<std::uint32_t>(static_cast<std::uint8_t>(input[0])) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(input[1])) << 8) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(input[2])) << 16) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(input[3])) << 24);
}

inline std::uint64_t loadU64(const std::byte* input) noexcept {
    std::uint64_t value = 0;
    for (int index = 0; index < 8; ++index) {
        value |= static_cast<std::uint64_t>(static_cast<std::uint8_t>(input[index])) << (index * 8);
    }
    return value;
}

} // namespace detail

struct Chunk {
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};

inline std::uint32_t chunkCount(std::span<const std::byte> payload) noexcept {
    return payload.size() < 4 ? 0 : detail::loadU32(payload.data());
}

inline std::vector<std::byte> buildChunkedPayload(std::span<const std::byte> payload,
                                                  const std::size_t chunkBytes,
                                                  std::vector<Chunk>& chunks) {
    chunks.clear();
    if (chunkBytes == 0 || payload.empty())
        return {};
    const std::size_t count = 1 + (payload.size() - 1) / chunkBytes;
    if (count > std::numeric_limits<std::uint32_t>::max() ||
        count > (std::numeric_limits<std::size_t>::max() - kChunkTableSize) / kChunkEntrySize)
        return {};
    const std::size_t tableBytes = kChunkTableSize + count * kChunkEntrySize;
    std::vector<std::byte> bytes(tableBytes + payload.size());
    detail::storeU32(bytes.data(), static_cast<std::uint32_t>(count));
    detail::storeU32(bytes.data() + 4, 0);
    std::uint64_t offset = 0;
    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t begin = index * chunkBytes;
        const std::size_t size = std::min(chunkBytes, payload.size() - begin);
        std::byte* entry = bytes.data() + kChunkTableSize + index * kChunkEntrySize;
        detail::storeU64(entry, offset);
        detail::storeU64(entry + 8, size);
        chunks.push_back(Chunk{offset, size});
        offset += size;
    }
    std::memcpy(bytes.data() + tableBytes, payload.data(), payload.size());
    return bytes;
}

inline bool readChunkTable(std::span<const std::byte> payload, std::vector<Chunk>& chunks,
                           std::size_t& dataOffset, std::string& error) {
    chunks.clear();
    if (payload.size() < kChunkTableSize) {
        error = "animation chunk table is truncated";
        return false;
    }
    const std::uint32_t count = detail::loadU32(payload.data());
    if (count == 0 || count > (payload.size() - kChunkTableSize) / kChunkEntrySize) {
        error = "animation chunk table is invalid";
        return false;
    }
    dataOffset = kChunkTableSize + static_cast<std::size_t>(count) * kChunkEntrySize;
    if (dataOffset > payload.size()) {
        error = "animation chunk table is truncated";
        return false;
    }
    const std::uint64_t dataBytes = payload.size() - dataOffset;
    std::uint64_t accumulated = 0;
    for (std::uint32_t index = 0; index < count; ++index) {
        const std::byte* entry = payload.data() + kChunkTableSize + index * kChunkEntrySize;
        const std::uint64_t offset = detail::loadU64(entry);
        const std::uint64_t size = detail::loadU64(entry + 8);
        if (offset != accumulated || size == 0 || size > dataBytes - accumulated) {
            error = "animation chunk table is invalid";
            return false;
        }
        chunks.push_back(Chunk{offset, size});
        accumulated += size;
    }
    if (accumulated != dataBytes) {
        error = "animation chunk table is invalid";
        return false;
    }
    return true;
}

inline std::vector<std::byte> assembleChunkedPayload(std::span<const std::byte> payload,
                                                     std::string& error) {
    std::vector<Chunk> chunks;
    std::size_t dataOffset = 0;
    if (!readChunkTable(payload, chunks, dataOffset, error))
        return {};
    std::vector<std::byte> result(payload.size() - dataOffset);
    for (const Chunk& chunk : chunks) {
        std::memcpy(result.data() + static_cast<std::size_t>(chunk.offset),
                    payload.data() + dataOffset + static_cast<std::size_t>(chunk.offset),
                    static_cast<std::size_t>(chunk.size));
    }
    return result;
}

inline std::array<std::byte, kHeaderSize> encodeHeader(const Header& header) noexcept {
    std::array<std::byte, kHeaderSize> bytes{};
    detail::storeU32(bytes.data(), kMagic);
    detail::storeU16(bytes.data() + 4, kVersion);
    detail::storeU16(bytes.data() + 6, header.flags);
    detail::storeU64(bytes.data() + 8, header.sourceHash);
    detail::storeU64(bytes.data() + 16, header.sourceBytes);
    detail::storeU64(bytes.data() + 24, header.payloadBytes);
    detail::storeU64(bytes.data() + 32, header.originalKeys);
    detail::storeU64(bytes.data() + 40, header.reducedKeys);
    detail::storeU32(bytes.data() + 48, std::bit_cast<std::uint32_t>(header.epsilon));
    detail::storeU64(bytes.data() + 52, header.payloadHash);
    return bytes;
}

inline bool decodeHeader(std::span<const std::byte> bytes, Header& header, std::string& error) {
    if (!hasMagic(bytes) || bytes.size() < kHeaderSize) {
        error = "invalid animation compression header";
        return false;
    }
    const std::uint16_t version = detail::loadU16(bytes.data() + 4);
    if (version != kVersion) {
        error = "unsupported animation compression version";
        return false;
    }
    header.flags = detail::loadU16(bytes.data() + 6);
    header.sourceHash = detail::loadU64(bytes.data() + 8);
    header.sourceBytes = detail::loadU64(bytes.data() + 16);
    header.payloadBytes = detail::loadU64(bytes.data() + 24);
    header.originalKeys = detail::loadU64(bytes.data() + 32);
    header.reducedKeys = detail::loadU64(bytes.data() + 40);
    const std::uint32_t epsilonBits = detail::loadU32(bytes.data() + 48);
    header.epsilon = std::bit_cast<float>(epsilonBits);
    header.payloadHash = detail::loadU64(bytes.data() + 52);
    return true;
}

} // namespace hbn::animation::abh
