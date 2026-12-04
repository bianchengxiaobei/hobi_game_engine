#include "scene_format.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <utility>

#include <hbn/scene/scene_loader.hpp>

namespace hbn::scene {
namespace {

struct MigrationStep {
    std::uint16_t from = 0;
    std::uint16_t to = 0;
    SceneMigrationFn apply = nullptr;
};

std::mutex gMigrationMutex;
std::vector<MigrationStep> gMigrations;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

constexpr std::array<std::byte, 4> kEnvelopeMagic{std::byte{'H'}, std::byte{'B'}, std::byte{'N'},
                                                  std::byte{'S'}};

std::uint16_t readU16(std::span<const std::byte> bytes, std::size_t offset) {
    return static_cast<std::uint16_t>(
        std::to_integer<std::uint8_t>(bytes[offset]) |
        (static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(bytes[offset + 1])) << 8U));
}

std::uint32_t readU32(std::span<const std::byte> bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset])) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 1])) << 8U) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 2])) << 16U) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 3])) << 24U);
}

void writeU16(std::vector<std::byte>& bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::byte>(value & 0xffU);
    bytes[offset + 1] = static_cast<std::byte>((value >> 8U) & 0xffU);
}

void writeU32(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value) {
    bytes[offset] = static_cast<std::byte>(value & 0xffU);
    bytes[offset + 1] = static_cast<std::byte>((value >> 8U) & 0xffU);
    bytes[offset + 2] = static_cast<std::byte>((value >> 16U) & 0xffU);
    bytes[offset + 3] = static_cast<std::byte>((value >> 24U) & 0xffU);
}

std::uint64_t readU64(std::span<const std::byte> bytes, std::size_t offset) {
    std::uint64_t value = 0;
    for (int index = 0; index < 8; ++index) {
        value |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(bytes[offset + index]))
                 << (index * 8);
    }
    return value;
}

void writeU64(std::vector<std::byte>& bytes, std::size_t offset, std::uint64_t value) {
    for (int index = 0; index < 8; ++index) {
        bytes[offset + index] = static_cast<std::byte>((value >> (index * 8)) & 0xffU);
    }
}

bool isEnvelope(std::span<const std::byte> bytes) {
    return bytes.size() >= kEnvelopeMagic.size() &&
           std::equal(kEnvelopeMagic.begin(), kEnvelopeMagic.end(), bytes.begin());
}

bool migratePayload(std::uint16_t version, std::span<const std::byte> input,
                    std::vector<std::byte>& output, std::string* error) {
    if (version > kSceneFormatVersion) {
        return fail(error, "unsupported scene format version " + std::to_string(version));
    }

    std::vector<MigrationStep> migrations;
    {
        std::lock_guard<std::mutex> lock(gMigrationMutex);
        migrations = gMigrations;
    }

    std::vector<std::byte> current(input.begin(), input.end());
    while (version < kSceneFormatVersion) {
        const auto step = std::find_if(
            migrations.begin(), migrations.end(),
            [version](const MigrationStep& candidate) { return candidate.from == version; });
        if (step == migrations.end()) {
            return fail(error, "no scene migration from version " + std::to_string(version));
        }
        std::vector<std::byte> next;
        std::string migrationError;
        if (!step->apply(current, next, &migrationError)) {
            if (migrationError.empty()) {
                migrationError = "scene migration failed";
            }
            return fail(error, std::move(migrationError));
        }
        current = std::move(next);
        version = step->to;
    }
    output = std::move(current);
    return true;
}

} // namespace

bool registerSceneMigration(std::uint16_t fromVersion, std::uint16_t toVersion,
                            SceneMigrationFn apply) {
    if (apply == nullptr || fromVersion >= toVersion) {
        return false;
    }
    std::lock_guard<std::mutex> lock(gMigrationMutex);
    const auto existing =
        std::find_if(gMigrations.begin(), gMigrations.end(),
                     [fromVersion](const MigrationStep& step) { return step.from == fromVersion; });
    if (existing != gMigrations.end()) {
        return false;
    }
    gMigrations.push_back(MigrationStep{fromVersion, toVersion, apply});
    return true;
}

namespace detail {

std::vector<std::byte> wrapScenePayload(std::span<const std::byte> payload,
                                        std::span<const std::byte> metadata) {
    if (payload.size() > std::numeric_limits<std::uint32_t>::max() ||
        metadata.size() > std::numeric_limits<std::uint32_t>::max() ||
        payload.size() + metadata.size() > std::numeric_limits<std::uint32_t>::max()) {
        return {};
    }
    std::vector<std::byte> result(kSceneEnvelopeHeaderSize + payload.size() + metadata.size(),
                                  std::byte{0});
    std::copy(kEnvelopeMagic.begin(), kEnvelopeMagic.end(), result.begin());
    writeU16(result, 4, kSceneFormatVersion);
    writeU16(result, 6, static_cast<std::uint16_t>(kSceneEnvelopeHeaderSize));
    writeU32(result, 8, static_cast<std::uint32_t>(payload.size()));
    writeU32(result, 12, static_cast<std::uint32_t>(metadata.size()));
    if (!payload.empty()) {
        std::copy(payload.begin(), payload.end(), result.begin() + kSceneEnvelopeHeaderSize);
    }
    if (!metadata.empty()) {
        std::copy(metadata.begin(), metadata.end(),
                  result.begin() + kSceneEnvelopeHeaderSize + payload.size());
    }
    return result;
}

bool unwrapScenePayload(std::span<const std::byte> bytes, std::vector<std::byte>& payload,
                        std::vector<std::byte>& metadata, std::string* error) {
    metadata.clear();
    if (!isEnvelope(bytes)) {
        payload.assign(bytes.begin(), bytes.end());
        return true;
    }
    if (bytes.size() < kSceneEnvelopeHeaderSize) {
        return fail(error, "scene envelope is smaller than its header");
    }
    const std::uint16_t version = readU16(bytes, 4);
    const std::uint16_t headerSize = readU16(bytes, 6);
    const std::uint32_t payloadSize = readU32(bytes, 8);
    const std::uint32_t metadataSize = readU32(bytes, 12);
    if (headerSize != kSceneEnvelopeHeaderSize) {
        return fail(error, "unsupported scene envelope header size");
    }
    if (static_cast<std::uint64_t>(payloadSize) + metadataSize !=
        bytes.size() - kSceneEnvelopeHeaderSize) {
        return fail(error, "scene envelope payload size mismatch");
    }
    const std::span<const std::byte> body = bytes.subspan(kSceneEnvelopeHeaderSize);
    if (!migratePayload(version, body.first(payloadSize), payload, error)) {
        return false;
    }
    if (metadataSize > 0) {
        const auto metadataBytes = body.subspan(payloadSize, metadataSize);
        metadata.assign(metadataBytes.begin(), metadataBytes.end());
    }
    return true;
}

std::vector<std::byte>
encodePrefabSourceMetadata(std::span<const ScenePrefabSourceRecord> sources) {
    if (sources.empty()) {
        return {};
    }
    constexpr std::size_t entrySize = 8 + 16 + 8 + 1;
    if (sources.size() > std::numeric_limits<std::uint32_t>::max()) {
        return {};
    }
    std::vector<std::byte> result(8 + sources.size() * entrySize, std::byte{0});
    writeU32(result, 0, 1);
    writeU32(result, 4, static_cast<std::uint32_t>(sources.size()));
    std::size_t offset = 8;
    for (const ScenePrefabSourceRecord& source : sources) {
        writeU64(result, offset, source.entity.value);
        for (std::size_t index = 0; index < source.guid.bytes.size(); ++index) {
            result[offset + 8 + index] = static_cast<std::byte>(source.guid.bytes[index]);
        }
        writeU64(result, offset + 24, source.sourceId.value);
        result[offset + 32] = static_cast<std::byte>(source.root ? 1 : 0);
        offset += entrySize;
    }
    return result;
}

bool decodePrefabSourceMetadata(std::span<const std::byte> metadata,
                                std::vector<ScenePrefabSourceRecord>& out, std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    constexpr std::size_t entrySize = 8 + 16 + 8 + 1;
    if (metadata.size() < 8 || readU32(metadata, 0) != 1) {
        return fail(error, "unsupported prefab source metadata");
    }
    const std::uint32_t count = readU32(metadata, 4);
    if (metadata.size() != 8 + static_cast<std::size_t>(count) * entrySize) {
        return fail(error, "prefab source metadata is malformed");
    }
    out.reserve(count);
    std::size_t offset = 8;
    for (std::uint32_t index = 0; index < count; ++index, offset += entrySize) {
        ScenePrefabSourceRecord record;
        record.entity = PersistentId(readU64(metadata, offset));
        for (std::size_t byteIndex = 0; byteIndex < record.guid.bytes.size(); ++byteIndex) {
            record.guid.bytes[byteIndex] =
                std::to_integer<std::uint8_t>(metadata[offset + 8 + byteIndex]);
        }
        record.sourceId = PersistentId(readU64(metadata, offset + 24));
        record.root = std::to_integer<std::uint8_t>(metadata[offset + 32]) != 0;
        out.push_back(record);
    }
    return true;
}

constexpr std::uint32_t kSceneMetadataMagic = 0x314D4258u;
constexpr std::uint32_t kSceneMetadataVersionMaterialProperty = 9;
constexpr std::uint32_t kSceneMetadataVersionAnimationGraph = 8;
constexpr std::uint32_t kSceneMetadataVersionTimeline = 7;
constexpr std::uint32_t kSceneMetadataVersionSpringBone = 6;
constexpr std::uint32_t kSceneMetadataVersionLOD = 5;
constexpr std::uint32_t kSceneMetadataVersionVideo = 4;
constexpr std::uint32_t kSceneMetadataVersion = 3;
constexpr std::uint32_t kSceneMetadataVersionBlendTree = 2;
constexpr std::uint32_t kSceneMetadataVersionLegacy = 1;
constexpr std::uint32_t kVfxMetadataVersion = 2;
constexpr std::uint32_t kVfxMetadataVersionLegacy = 1;
constexpr std::uint32_t kAnimationBlendTreeMetadataVersion = 1;
constexpr std::uint32_t kAnimationGraphMetadataVersion = 1;
constexpr std::uint32_t kAnimatorControllerMetadataVersion = 1;
constexpr std::uint32_t kAnimationIKMetadataVersion = 1;
constexpr std::uint32_t kVideoPlayerMetadataVersion = 1;
constexpr std::uint32_t kAnimationLODMetadataVersion = 1;
constexpr std::uint32_t kMaterialPropertyBlockMetadataVersion = 1;
constexpr std::uint32_t kSpringBoneMetadataVersion = 1;
constexpr std::uint32_t kSoftBodyMetadataVersion = 1;
constexpr std::uint32_t kDestructibleMetadataVersion = 1;
constexpr std::uint32_t kTimelinePlayerConfigMetadataVersion = 1;
constexpr std::uint8_t kAnimationIKRig = 1u << 0;
constexpr std::uint8_t kAnimationIKFoot = 1u << 1;
constexpr std::uint8_t kAnimationIKHand = 1u << 2;
constexpr std::uint8_t kAnimationIKLookAt = 1u << 3;
constexpr std::uint8_t kAnimationIKAll =
    kAnimationIKRig | kAnimationIKFoot | kAnimationIKHand | kAnimationIKLookAt;
constexpr std::size_t kSceneMetadataHeaderSizeV1 = 16;
constexpr std::size_t kSceneMetadataHeaderSizeV2 = 20;
constexpr std::size_t kSceneMetadataHeaderSize = 24;
constexpr std::size_t kSceneMetadataHeaderSizeVideo = 28;
constexpr std::size_t kSceneMetadataHeaderSizeLOD = 32;
constexpr std::size_t kSceneMetadataSoftBodySizeOffset = 36;
constexpr std::size_t kSceneMetadataDestructibleSizeOffset = 40;
constexpr std::size_t kSceneMetadataHeaderSizeV6 = 44;
constexpr std::size_t kSceneMetadataTimelineSizeOffset = 44;
constexpr std::size_t kSceneMetadataHeaderSizeV7 = 48;
constexpr std::size_t kSceneMetadataAnimationGraphSizeOffset = 48;
constexpr std::size_t kSceneMetadataAnimatorControllerSizeOffset = 52;
constexpr std::size_t kSceneMetadataMaterialPropertySizeOffset = 56;
constexpr std::size_t kSceneMetadataHeaderSizeV9 = 60;
constexpr std::size_t kSceneMetadataHeaderSizeV8 = 56;
constexpr std::uint32_t kMaxMetadataEntries = 1000000u;
constexpr std::size_t kMaxDestructibleParts = 64;

void appendU8(std::vector<std::byte>& out, const std::uint8_t value) {
    out.push_back(static_cast<std::byte>(value));
}

void appendU32(std::vector<std::byte>& out, const std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xffu));
    }
}

void appendU64(std::vector<std::byte>& out, const std::uint64_t value) {
    for (int shift = 0; shift < 64; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xffu));
    }
}

void appendF32(std::vector<std::byte>& out, const float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    appendU32(out, bits);
}

void appendF64(std::vector<std::byte>& out, const double value) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    appendU64(out, bits);
}

void appendBytes(std::vector<std::byte>& out, const std::span<const std::byte> bytes) {
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void appendString(std::vector<std::byte>& out, const std::string& value) {
    appendU32(out, static_cast<std::uint32_t>(value.size()));
    for (const char character : value) {
        out.push_back(static_cast<std::byte>(static_cast<std::uint8_t>(character)));
    }
}

void appendVec4(std::vector<std::byte>& out, const Vec4& value) {
    appendF32(out, value.x);
    appendF32(out, value.y);
    appendF32(out, value.z);
    appendF32(out, value.w);
}

void appendFloatCurve(std::vector<std::byte>& out, const vfx::VfxFloatCurve& curve) {
    const std::uint32_t count = std::min<std::uint32_t>(
        curve.count, static_cast<std::uint32_t>(vfx::VfxFloatCurve::kMaxKeys));
    appendU32(out, count);
    for (std::uint32_t index = 0; index < count; ++index) {
        appendF32(out, curve.keys[index].time);
        appendF32(out, curve.keys[index].value);
    }
}

void appendColorGradient(std::vector<std::byte>& out, const vfx::VfxColorGradient& gradient) {
    const std::uint32_t count = std::min<std::uint32_t>(
        gradient.count, static_cast<std::uint32_t>(vfx::VfxColorGradient::kMaxKeys));
    appendU32(out, count);
    for (std::uint32_t index = 0; index < count; ++index) {
        appendF32(out, gradient.keys[index].time);
        appendVec4(out, gradient.keys[index].color);
    }
}

struct ByteReader {
    std::span<const std::byte> bytes;
    std::size_t offset = 0;

    bool valid() const noexcept { return offset <= bytes.size(); }
    std::size_t remaining() const noexcept { return bytes.size() - offset; }

    bool readU8(std::uint8_t& value) {
        if (remaining() < 1) {
            return false;
        }
        value = std::to_integer<std::uint8_t>(bytes[offset++]);
        return true;
    }

    bool readU32(std::uint32_t& value) {
        if (remaining() < 4) {
            return false;
        }
        value = hbn::scene::readU32(bytes, offset);
        offset += 4;
        return true;
    }

    bool readU64(std::uint64_t& value) {
        if (remaining() < 8) {
            return false;
        }
        value = hbn::scene::readU64(bytes, offset);
        offset += 8;
        return true;
    }

    bool readF32(float& value) {
        std::uint32_t bits = 0;
        if (!readU32(bits)) {
            return false;
        }
        std::memcpy(&value, &bits, sizeof(value));
        return true;
    }

    bool readF64(double& value) {
        std::uint64_t bits = 0;
        if (!readU64(bits)) {
            return false;
        }
        std::memcpy(&value, &bits, sizeof(value));
        return true;
    }

    bool readString(std::string& value) {
        std::uint32_t length = 0;
        if (!readU32(length) || length > remaining()) {
            return false;
        }
        value.assign(reinterpret_cast<const char*>(bytes.data() + offset), length);
        offset += length;
        return true;
    }
};

bool readVec4(ByteReader& reader, Vec4& value) {
    return reader.readF32(value.x) && reader.readF32(value.y) && reader.readF32(value.z) &&
           reader.readF32(value.w);
}

bool readFloatCurve(ByteReader& reader, vfx::VfxFloatCurve& curve) {
    std::uint32_t count = 0;
    if (!reader.readU32(count) ||
        count > static_cast<std::uint32_t>(vfx::VfxFloatCurve::kMaxKeys)) {
        return false;
    }
    curve = {};
    curve.count = count;
    for (std::uint32_t index = 0; index < count; ++index) {
        if (!reader.readF32(curve.keys[index].time) || !reader.readF32(curve.keys[index].value)) {
            return false;
        }
    }
    return true;
}

bool readColorGradient(ByteReader& reader, vfx::VfxColorGradient& gradient) {
    std::uint32_t count = 0;
    if (!reader.readU32(count) ||
        count > static_cast<std::uint32_t>(vfx::VfxColorGradient::kMaxKeys)) {
        return false;
    }
    gradient = {};
    gradient.count = count;
    for (std::uint32_t index = 0; index < count; ++index) {
        if (!reader.readF32(gradient.keys[index].time) ||
            !readVec4(reader, gradient.keys[index].color)) {
            return false;
        }
    }
    return true;
}

void appendEffect(std::vector<std::byte>& out, const vfx::VfxEffectDesc& effect) {
    appendString(out, effect.name);
    appendF32(out, effect.emissionRate);
    appendF32(out, effect.lifetime);
    appendF32(out, effect.startSpeed);
    appendF32(out, effect.gravity.x);
    appendF32(out, effect.gravity.y);
    appendF32(out, effect.gravity.z);
    appendF32(out, effect.size);
    appendF32(out, effect.duration);
    appendU8(out, effect.looping ? 1u : 0u);
    appendU32(out, effect.maxParticles);
    appendU32(out, effect.seed);
    appendVec4(out, effect.color);
    appendColorGradient(out, effect.colorOverLife);
    appendFloatCurve(out, effect.sizeOverLife);
    appendFloatCurve(out, effect.alphaOverLife);
    appendFloatCurve(out, effect.emissionOverLife);
    appendFloatCurve(out, effect.lifetimeOverLife);
    appendU8(out, effect.softParticles ? 1u : 0u);
    appendU8(out, effect.unlit ? 1u : 0u);
    appendF32(out, effect.softDistance);
}

bool readEffect(ByteReader& reader, vfx::VfxEffectDesc& effect, const bool hasSoftDistance) {
    std::uint8_t looping = 0;
    std::uint8_t softParticles = 0;
    std::uint8_t unlit = 0;
    if (!reader.readString(effect.name) || !reader.readF32(effect.emissionRate) ||
        !reader.readF32(effect.lifetime) || !reader.readF32(effect.startSpeed) ||
        !reader.readF32(effect.gravity.x) || !reader.readF32(effect.gravity.y) ||
        !reader.readF32(effect.gravity.z) || !reader.readF32(effect.size) ||
        !reader.readF32(effect.duration) || !reader.readU8(looping) ||
        !reader.readU32(effect.maxParticles) || !reader.readU32(effect.seed) ||
        !readVec4(reader, effect.color) || !readColorGradient(reader, effect.colorOverLife) ||
        !readFloatCurve(reader, effect.sizeOverLife) ||
        !readFloatCurve(reader, effect.alphaOverLife) ||
        !readFloatCurve(reader, effect.emissionOverLife) ||
        !readFloatCurve(reader, effect.lifetimeOverLife) || !reader.readU8(softParticles) ||
        !reader.readU8(unlit)) {
        return false;
    }
    if (hasSoftDistance && !reader.readF32(effect.softDistance)) {
        return false;
    }
    effect.looping = looping != 0;
    effect.softParticles = softParticles != 0;
    effect.unlit = unlit != 0;
    return true;
}

void appendEmitter(std::vector<std::byte>& out, const vfx::VfxEmitter& emitter) {
    appendEffect(out, emitter.effect);
    appendString(out, emitter.assetPath);
    appendU32(out, static_cast<std::uint32_t>(emitter.properties.size()));
    for (const vfx::VfxProperty& property : emitter.properties) {
        appendString(out, property.name);
        appendU32(out, static_cast<std::uint32_t>(property.kind));
        for (const float value : property.values) {
            appendF32(out, value);
        }
    }
    appendU8(out, emitter.playing ? 1u : 0u);
    appendU8(out, emitter.playOnAwake ? 1u : 0u);
    appendF32(out, emitter.playRate);
    appendU8(out, emitter.gpuUseEffectDesc ? 1u : 0u);
    appendU32(out, static_cast<std::uint32_t>(emitter.sortingLayer));
    appendU32(out, static_cast<std::uint32_t>(emitter.sortingOrder));
    appendU32(out, static_cast<std::uint32_t>(emitter.rendererPriority));
}

bool readEmitter(ByteReader& reader, vfx::VfxEmitter& emitter, const bool hasSoftDistance) {
    emitter = {};
    std::uint32_t propertyCount = 0;
    std::uint8_t playing = 0;
    std::uint8_t playOnAwake = 0;
    std::uint8_t gpuUseEffectDesc = 0;
    std::uint32_t sortingLayer = 0;
    std::uint32_t sortingOrder = 0;
    std::uint32_t rendererPriority = 0;
    if (!readEffect(reader, emitter.effect, hasSoftDistance) ||
        !reader.readString(emitter.assetPath) || !reader.readU32(propertyCount) ||
        propertyCount > 4096u) {
        return false;
    }
    emitter.properties.reserve(propertyCount);
    for (std::uint32_t index = 0; index < propertyCount; ++index) {
        vfx::VfxProperty property;
        std::uint32_t kind = 0;
        if (!reader.readString(property.name) || !reader.readU32(kind) ||
            kind > static_cast<std::uint32_t>(vfx::VfxPropertyKind::Color)) {
            return false;
        }
        property.kind = static_cast<vfx::VfxPropertyKind>(kind);
        for (float& value : property.values) {
            if (!reader.readF32(value)) {
                return false;
            }
        }
        emitter.properties.push_back(std::move(property));
    }
    if (!reader.readU8(playing) || !reader.readU8(playOnAwake) ||
        !reader.readF32(emitter.playRate) || !reader.readU8(gpuUseEffectDesc) ||
        !reader.readU32(sortingLayer) || !reader.readU32(sortingOrder) ||
        !reader.readU32(rendererPriority)) {
        return false;
    }
    emitter.playing = playing != 0;
    emitter.playOnAwake = playOnAwake != 0;
    emitter.gpuUseEffectDesc = gpuUseEffectDesc != 0;
    emitter.sortingLayer = static_cast<std::int32_t>(sortingLayer);
    emitter.sortingOrder = static_cast<std::int32_t>(sortingOrder);
    emitter.rendererPriority = static_cast<std::int32_t>(rendererPriority);
    return true;
}

std::vector<std::byte> encodeVfxEmitterMetadata(std::span<const SceneVfxEmitterRecord> emitters) {
    if (emitters.empty()) {
        return {};
    }
    if (emitters.size() > std::numeric_limits<std::uint32_t>::max()) {
        return {};
    }
    std::vector<std::byte> result;
    appendU32(result, kVfxMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(emitters.size()));
    for (const SceneVfxEmitterRecord& record : emitters) {
        appendU64(result, record.entity.value);
        appendEmitter(result, record.emitter);
    }
    return result;
}

bool decodeVfxEmitterMetadata(std::span<const std::byte> metadata,
                              std::vector<SceneVfxEmitterRecord>& out, std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }

    ByteReader reader{metadata};
    std::uint32_t version = 0;
    std::uint32_t count = 0;
    if (!reader.readU32(version) ||
        (version != kVfxMetadataVersionLegacy && version != kVfxMetadataVersion) ||
        !reader.readU32(count) || count > 1000000u) {
        return fail(error, "unsupported vfx emitter metadata");
    }
    const bool hasSoftDistance = version >= kVfxMetadataVersion;
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneVfxEmitterRecord record;
        std::uint64_t entity = 0;
        if (!reader.readU64(entity) || !readEmitter(reader, record.emitter, hasSoftDistance)) {
            return fail(error, "vfx emitter metadata is malformed");
        }
        record.entity = PersistentId(entity);
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "vfx emitter metadata has trailing bytes");
    }
    return true;
}

constexpr std::uint32_t kMaxMaterialPropertyNameLength = 128;
constexpr std::uint32_t kMaxMaterialPropertyBlockProperties = 256;

std::vector<std::byte>
encodeMaterialPropertyBlockMetadata(std::span<const SceneMaterialPropertyBlockRecord> blocks) {
    if (blocks.empty()) {
        return {};
    }
    if (blocks.size() > kMaxMetadataEntries) {
        return {};
    }
    std::vector<std::byte> result;
    appendU32(result, kMaterialPropertyBlockMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(blocks.size()));
    for (const SceneMaterialPropertyBlockRecord& record : blocks) {
        if (record.block.properties.size() > kMaxMaterialPropertyBlockProperties) {
            return {};
        }
        appendU64(result, record.entity.value);
        appendU32(result, static_cast<std::uint32_t>(record.block.properties.size()));
        for (const MaterialPropertyValue& property : record.block.properties) {
            if (property.name.empty() || property.name.size() > kMaxMaterialPropertyNameLength ||
                property.components == 0 || property.components > 4) {
                return {};
            }
            for (const float component : property.value) {
                if (!std::isfinite(component)) {
                    return {};
                }
            }
            appendString(result, property.name);
            appendU8(result, property.components);
            for (const float component : property.value) {
                appendF32(result, component);
            }
        }
    }
    return result;
}

bool decodeMaterialPropertyBlockMetadata(std::span<const std::byte> metadata,
                                         std::vector<SceneMaterialPropertyBlockRecord>& out,
                                         std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    if (metadata.size() < 8 || readU32(metadata, 0) != kMaterialPropertyBlockMetadataVersion) {
        return fail(error, "unsupported material property block metadata");
    }
    const std::uint32_t count = readU32(metadata, 4);
    if (count > kMaxMetadataEntries) {
        return fail(error, "material property block metadata is malformed");
    }
    ByteReader reader{metadata, 8};
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneMaterialPropertyBlockRecord record;
        std::uint64_t entity = 0;
        std::uint32_t propertyCount = 0;
        if (!reader.readU64(entity) || !reader.readU32(propertyCount) ||
            propertyCount > kMaxMaterialPropertyBlockProperties) {
            return fail(error, "material property block metadata is malformed");
        }
        record.block.properties.reserve(propertyCount);
        for (std::uint32_t propertyIndex = 0; propertyIndex < propertyCount; ++propertyIndex) {
            MaterialPropertyValue property;
            if (!reader.readString(property.name) || property.name.empty() ||
                property.name.size() > kMaxMaterialPropertyNameLength ||
                !reader.readU8(property.components) || property.components == 0 ||
                property.components > 4) {
                return fail(error, "material property block metadata is malformed");
            }
            for (float& component : property.value) {
                if (!reader.readF32(component) || !std::isfinite(component)) {
                    return fail(error, "material property block metadata is malformed");
                }
            }
            record.block.properties.push_back(std::move(property));
        }
        record.entity = PersistentId(entity);
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "material property block metadata has trailing bytes");
    }
    return true;
}

std::vector<std::byte>
encodeAnimationBlendTreeMetadata(std::span<const SceneAnimationBlendTreeRecord> blendTrees) {
    if (blendTrees.empty()) {
        return {};
    }
    if (blendTrees.size() > kMaxMetadataEntries) {
        return {};
    }
    std::vector<std::byte> result;
    appendU32(result, kAnimationBlendTreeMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(blendTrees.size()));
    for (const SceneAnimationBlendTreeRecord& record : blendTrees) {
        appendU64(result, record.entity.value);
        appendU8(result, record.blendTree.enabled ? 1u : 0u);
        appendU8(result, static_cast<std::uint8_t>(record.blendTree.mode));
        appendF32(result, record.blendTree.parameterX);
        appendF32(result, record.blendTree.parameterY);
        appendU8(result, record.blendTree.synchronizePhase ? 1u : 0u);
        if (record.blendTree.samples.size() > kMaxMetadataEntries) {
            return {};
        }
        appendU32(result, static_cast<std::uint32_t>(record.blendTree.samples.size()));
        for (const AnimationBlendSample& sample : record.blendTree.samples) {
            appendU32(result, static_cast<std::uint32_t>(sample.clipIndex));
            appendF32(result, sample.x);
            appendF32(result, sample.y);
        }
    }
    return result;
}

namespace {

void appendI32(std::vector<std::byte>& out, const std::int32_t value) {
    appendU32(out, static_cast<std::uint32_t>(value));
}

bool readI32(ByteReader& reader, std::int32_t& value) {
    std::uint32_t raw = 0;
    if (!reader.readU32(raw)) {
        return false;
    }
    if (raw > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()) &&
        raw != std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    value = static_cast<std::int32_t>(raw);
    return true;
}

bool encodeAnimationGraphLayer(std::vector<std::byte>& out, const AnimationGraphLayer& layer) {
    if (layer.boneMask.size() > kMaxMetadataEntries || layer.states.size() > kMaxMetadataEntries ||
        layer.transitions.size() > kMaxMetadataEntries) {
        return false;
    }
    appendString(out, layer.name);
    appendU8(out, layer.additive ? 1u : 0u);
    appendF32(out, layer.weight);
    appendF32(out, layer.targetWeight);
    appendF32(out, layer.fadeSpeed);
    appendU32(out, static_cast<std::uint32_t>(layer.boneMask.size()));
    for (const float weight : layer.boneMask) {
        appendF32(out, weight);
    }
    appendU32(out, static_cast<std::uint32_t>(layer.states.size()));
    for (const AnimationGraphState& state : layer.states) {
        if (state.samples.size() > kMaxMetadataEntries) {
            return false;
        }
        appendString(out, state.name);
        appendI32(out, state.clipIndex);
        appendU8(out, state.useBlendTree ? 1u : 0u);
        appendU8(out, static_cast<std::uint8_t>(state.blendMode));
        appendI32(out, state.blendParameterX);
        appendI32(out, state.blendParameterY);
        appendU8(out, state.synchronizePhase ? 1u : 0u);
        appendU32(out, static_cast<std::uint32_t>(state.samples.size()));
        for (const AnimationBlendSample& sample : state.samples) {
            appendI32(out, sample.clipIndex);
            appendF32(out, sample.x);
            appendF32(out, sample.y);
        }
        appendF32(out, state.speed);
        appendU8(out, state.loop ? 1u : 0u);
    }
    appendU32(out, static_cast<std::uint32_t>(layer.transitions.size()));
    for (const AnimationGraphTransition& transition : layer.transitions) {
        if (transition.conditions.size() > kMaxMetadataEntries) {
            return false;
        }
        appendI32(out, transition.fromState);
        appendI32(out, transition.toState);
        appendU8(out, static_cast<std::uint8_t>(transition.trigger));
        appendU64(out, transition.marker);
        appendU8(out, transition.hasExitTime ? 1u : 0u);
        appendF32(out, transition.exitTime);
        appendU8(out, transition.synchronizePhase ? 1u : 0u);
        appendF32(out, transition.fadeDuration);
        appendU8(out, static_cast<std::uint8_t>(transition.fadeMode));
        appendU32(out, static_cast<std::uint32_t>(transition.conditions.size()));
        for (const AnimationTransitionCondition& condition : transition.conditions) {
            appendI32(out, condition.parameter);
            appendU8(out, static_cast<std::uint8_t>(condition.op));
            appendF32(out, condition.threshold);
        }
    }
    appendI32(out, layer.defaultState);
    return true;
}

bool decodeAnimationGraphLayer(ByteReader& reader, AnimationGraphLayer& layer, std::string* error) {
    std::uint8_t additive = 0;
    std::uint32_t boneMaskCount = 0;
    std::uint32_t stateCount = 0;
    std::uint32_t transitionCount = 0;
    if (!reader.readString(layer.name) || !reader.readU8(additive) ||
        !reader.readF32(layer.weight) || !reader.readF32(layer.targetWeight) ||
        !reader.readF32(layer.fadeSpeed) || !reader.readU32(boneMaskCount) ||
        boneMaskCount > kMaxMetadataEntries) {
        return fail(error, "animation graph layer header is malformed");
    }
    layer.additive = additive != 0;
    layer.boneMask.reserve(boneMaskCount);
    for (std::uint32_t index = 0; index < boneMaskCount; ++index) {
        float weight = 0.0f;
        if (!reader.readF32(weight)) {
            return fail(error, "animation graph layer bone mask is malformed");
        }
        layer.boneMask.push_back(weight);
    }
    if (!reader.readU32(stateCount) || stateCount > kMaxMetadataEntries) {
        return fail(error, "animation graph layer state count is malformed");
    }
    layer.states.reserve(stateCount);
    for (std::uint32_t stateIndex = 0; stateIndex < stateCount; ++stateIndex) {
        AnimationGraphState state;
        std::uint8_t useBlendTree = 0;
        std::uint8_t blendMode = 0;
        std::uint8_t synchronizePhase = 0;
        std::uint8_t loop = 0;
        std::uint32_t sampleCount = 0;
        if (!reader.readString(state.name) || !readI32(reader, state.clipIndex) ||
            !reader.readU8(useBlendTree) || !reader.readU8(blendMode) ||
            blendMode > static_cast<std::uint8_t>(AnimationBlendMode::Cartesian2D) ||
            !readI32(reader, state.blendParameterX) || !readI32(reader, state.blendParameterY) ||
            !reader.readU8(synchronizePhase) || !reader.readU32(sampleCount) ||
            sampleCount > kMaxMetadataEntries) {
            return fail(error, "animation graph layer state header is malformed");
        }
        state.useBlendTree = useBlendTree != 0;
        state.blendMode = static_cast<AnimationBlendMode>(blendMode);
        state.synchronizePhase = synchronizePhase != 0;
        state.samples.reserve(sampleCount);
        for (std::uint32_t sampleIndex = 0; sampleIndex < sampleCount; ++sampleIndex) {
            AnimationBlendSample sample;
            if (!readI32(reader, sample.clipIndex) || !reader.readF32(sample.x) ||
                !reader.readF32(sample.y)) {
                return fail(error, "animation graph layer sample is malformed");
            }
            state.samples.push_back(sample);
        }
        if (!reader.readF32(state.speed) || !reader.readU8(loop)) {
            return fail(error, "animation graph layer state tail is malformed");
        }
        state.loop = loop != 0;
        layer.states.push_back(std::move(state));
    }
    if (!reader.readU32(transitionCount) || transitionCount > kMaxMetadataEntries) {
        return fail(error, "animation graph layer transition count is malformed");
    }
    layer.transitions.reserve(transitionCount);
    for (std::uint32_t transitionIndex = 0; transitionIndex < transitionCount; ++transitionIndex) {
        AnimationGraphTransition transition;
        std::uint8_t trigger = 0;
        std::uint8_t hasExitTime = 0;
        std::uint8_t synchronizePhase = 0;
        std::uint8_t fadeMode = 0;
        std::uint32_t conditionCount = 0;
        if (!readI32(reader, transition.fromState) || !readI32(reader, transition.toState) ||
            !reader.readU8(trigger) ||
            trigger > static_cast<std::uint8_t>(AnimationStateTrigger::Marker) ||
            !reader.readU64(transition.marker) || !reader.readU8(hasExitTime) ||
            !reader.readF32(transition.exitTime) || !reader.readU8(synchronizePhase) ||
            !reader.readF32(transition.fadeDuration) || !reader.readU8(fadeMode) ||
            fadeMode > static_cast<std::uint8_t>(AnimationFadeMode::NormalizedFromStart) ||
            !reader.readU32(conditionCount) || conditionCount > kMaxMetadataEntries) {
            return fail(error, "animation graph layer transition is malformed");
        }
        transition.trigger = static_cast<AnimationStateTrigger>(trigger);
        transition.hasExitTime = hasExitTime != 0;
        transition.synchronizePhase = synchronizePhase != 0;
        transition.fadeMode = static_cast<AnimationFadeMode>(fadeMode);
        transition.conditions.reserve(conditionCount);
        for (std::uint32_t conditionIndex = 0; conditionIndex < conditionCount; ++conditionIndex) {
            AnimationTransitionCondition condition;
            std::uint8_t op = 0;
            if (!readI32(reader, condition.parameter) || !reader.readU8(op) ||
                op > static_cast<std::uint8_t>(AnimationConditionOp::Trigger) ||
                !reader.readF32(condition.threshold)) {
                return fail(error, "animation graph layer condition is malformed");
            }
            condition.op = static_cast<AnimationConditionOp>(op);
            transition.conditions.push_back(condition);
        }
        layer.transitions.push_back(std::move(transition));
    }
    if (!readI32(reader, layer.defaultState)) {
        return fail(error, "animation graph layer default state is malformed");
    }
    return true;
}

} // namespace

std::vector<std::byte>
encodeAnimationGraphMetadata(std::span<const SceneAnimationGraphRecord> graphs) {
    if (graphs.empty() || graphs.size() > kMaxMetadataEntries) {
        return {};
    }
    std::vector<std::byte> result;
    appendU32(result, kAnimationGraphMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(graphs.size()));
    for (const SceneAnimationGraphRecord& record : graphs) {
        if (record.graph.parameters.size() > kMaxMetadataEntries ||
            record.graph.layers.size() > kMaxMetadataEntries) {
            return {};
        }
        appendU64(result, record.entity.value);
        appendU8(result, record.graph.enabled ? 1u : 0u);
        appendU32(result, static_cast<std::uint32_t>(record.graph.parameters.size()));
        for (const AnimationParameter& parameter : record.graph.parameters) {
            appendString(result, parameter.name);
            appendU8(result, static_cast<std::uint8_t>(parameter.type));
            appendF32(result, parameter.defaultValue);
            appendU8(result, parameter.defaultBool ? 1u : 0u);
        }
        appendU32(result, static_cast<std::uint32_t>(record.graph.layers.size()));
        for (const AnimationGraphLayer& layer : record.graph.layers) {
            if (!encodeAnimationGraphLayer(result, layer)) {
                return {};
            }
        }
    }
    return result;
}

bool decodeAnimationGraphMetadata(std::span<const std::byte> metadata,
                                  std::vector<SceneAnimationGraphRecord>& out, std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    ByteReader reader{metadata};
    std::uint32_t version = 0;
    std::uint32_t count = 0;
    if (!reader.readU32(version) || version != kAnimationGraphMetadataVersion ||
        !reader.readU32(count) || count > kMaxMetadataEntries) {
        return fail(error, "unsupported animation graph metadata");
    }
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneAnimationGraphRecord record;
        std::uint8_t enabled = 0;
        std::uint32_t parameterCount = 0;
        std::uint32_t layerCount = 0;
        if (!reader.readU64(record.entity.value) || !reader.readU8(enabled) ||
            !reader.readU32(parameterCount) || parameterCount > kMaxMetadataEntries) {
            return fail(error, "animation graph metadata header is malformed at " +
                                   std::to_string(reader.offset));
        }
        record.graph.enabled = enabled != 0;
        record.graph.parameters.reserve(parameterCount);
        for (std::uint32_t parameterIndex = 0; parameterIndex < parameterCount; ++parameterIndex) {
            AnimationParameter parameter;
            std::uint8_t type = 0;
            std::uint8_t defaultBool = 0;
            if (!reader.readString(parameter.name)) {
                return fail(error, "animation graph parameter name is malformed at " +
                                       std::to_string(reader.offset));
            }
            if (!reader.readU8(type)) {
                return fail(error, "animation graph parameter type is malformed at " +
                                       std::to_string(reader.offset));
            }
            if (type > static_cast<std::uint8_t>(AnimationParameterType::Trigger)) {
                return fail(error, "animation graph parameter type is invalid at " +
                                       std::to_string(reader.offset) + " value " +
                                       std::to_string(type));
            }
            if (!reader.readF32(parameter.defaultValue)) {
                return fail(error, "animation graph parameter default is malformed at " +
                                       std::to_string(reader.offset));
            }
            if (!reader.readU8(defaultBool)) {
                return fail(error, "animation graph parameter bool is malformed at " +
                                       std::to_string(reader.offset));
            }
            parameter.type = static_cast<AnimationParameterType>(type);
            parameter.defaultBool = defaultBool != 0;
            record.graph.parameters.push_back(std::move(parameter));
        }
        if (!reader.readU32(layerCount) || layerCount > kMaxMetadataEntries) {
            return fail(error, "animation graph layer count is malformed at " +
                                   std::to_string(reader.offset));
        }
        record.graph.layers.reserve(layerCount);
        for (std::uint32_t layerIndex = 0; layerIndex < layerCount; ++layerIndex) {
            AnimationGraphLayer layer;
            if (!decodeAnimationGraphLayer(reader, layer, error)) {
                return false;
            }
            record.graph.layers.push_back(std::move(layer));
        }
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "animation graph metadata has trailing bytes");
    }
    return true;
}

std::vector<std::byte>
encodeAnimatorControllerMetadata(std::span<const SceneAnimatorControllerRecord> controllers) {
    if (controllers.empty() || controllers.size() > kMaxMetadataEntries) {
        return {};
    }
    std::vector<std::byte> result;
    appendU32(result, kAnimatorControllerMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(controllers.size()));
    for (const SceneAnimatorControllerRecord& record : controllers) {
        appendU64(result, record.entity.value);
        for (const std::uint8_t byte : record.controller.controller.bytes) {
            appendU8(result, byte);
        }
        appendU8(result, record.controller.enabled ? 1u : 0u);
    }
    return result;
}

bool decodeAnimatorControllerMetadata(std::span<const std::byte> metadata,
                                      std::vector<SceneAnimatorControllerRecord>& out,
                                      std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    ByteReader reader{metadata};
    std::uint32_t version = 0;
    std::uint32_t count = 0;
    if (!reader.readU32(version) || version != kAnimatorControllerMetadataVersion ||
        !reader.readU32(count) || count > kMaxMetadataEntries) {
        return fail(error, "unsupported animator controller metadata");
    }
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneAnimatorControllerRecord record;
        if (!reader.readU64(record.entity.value) ||
            reader.remaining() < record.controller.controller.bytes.size()) {
            return fail(error, "animator controller metadata is malformed");
        }
        for (std::uint8_t& byte : record.controller.controller.bytes) {
            if (!reader.readU8(byte)) {
                return fail(error, "animator controller metadata is malformed");
            }
        }
        std::uint8_t enabled = 0;
        if (!reader.readU8(enabled)) {
            return fail(error, "animator controller metadata is malformed");
        }
        record.controller.enabled = enabled != 0;
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "animator controller metadata has trailing bytes");
    }
    return true;
}

bool decodeAnimationBlendTreeMetadata(std::span<const std::byte> metadata,
                                      std::vector<SceneAnimationBlendTreeRecord>& out,
                                      std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    ByteReader reader{metadata};
    std::uint32_t version = 0;
    std::uint32_t count = 0;
    if (!reader.readU32(version) || version != kAnimationBlendTreeMetadataVersion ||
        !reader.readU32(count) || count > kMaxMetadataEntries) {
        return fail(error, "unsupported animation blend tree metadata");
    }
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneAnimationBlendTreeRecord record;
        std::uint64_t entity = 0;
        std::uint8_t enabled = 0;
        std::uint8_t mode = 0;
        std::uint8_t synchronize = 0;
        std::uint32_t sampleCount = 0;
        if (!reader.readU64(entity) || !reader.readU8(enabled) || !reader.readU8(mode) ||
            !reader.readF32(record.blendTree.parameterX) ||
            !reader.readF32(record.blendTree.parameterY) || !reader.readU8(synchronize) ||
            !reader.readU32(sampleCount) || sampleCount > kMaxMetadataEntries ||
            mode > static_cast<std::uint8_t>(AnimationBlendMode::Cartesian2D)) {
            return fail(error, "animation blend tree metadata is malformed");
        }
        record.entity = PersistentId(entity);
        record.blendTree.enabled = enabled != 0;
        record.blendTree.mode = static_cast<AnimationBlendMode>(mode);
        record.blendTree.synchronizePhase = synchronize != 0;
        record.blendTree.samples.reserve(sampleCount);
        for (std::uint32_t sampleIndex = 0; sampleIndex < sampleCount; ++sampleIndex) {
            std::uint32_t clipIndex = 0;
            AnimationBlendSample sample;
            if (!reader.readU32(clipIndex) ||
                clipIndex > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()) ||
                !reader.readF32(sample.x) || !reader.readF32(sample.y)) {
                return fail(error, "animation blend tree metadata is malformed");
            }
            sample.clipIndex = static_cast<std::int32_t>(clipIndex);
            record.blendTree.samples.push_back(sample);
        }
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "animation blend tree metadata has trailing bytes");
    }
    return true;
}

void appendAnimationIKTarget(std::vector<std::byte>& out, const AnimationIKTarget& target) {
    appendU8(out, static_cast<std::uint8_t>(target.space));
    appendU64(out, target.entity.value);
    appendF32(out, target.position.x);
    appendF32(out, target.position.y);
    appendF32(out, target.position.z);
    appendF32(out, target.rotation.x);
    appendF32(out, target.rotation.y);
    appendF32(out, target.rotation.z);
    appendF32(out, target.rotation.w);
    appendF32(out, target.positionWeight);
    appendF32(out, target.rotationWeight);
}

bool readAnimationIKTarget(ByteReader& reader, AnimationIKTarget& target) {
    std::uint8_t space = 0;
    std::uint64_t entity = 0;
    if (!reader.readU8(space) || !reader.readU64(entity) ||
        space > static_cast<std::uint8_t>(AnimationIKSpace::Entity) ||
        !reader.readF32(target.position.x) || !reader.readF32(target.position.y) ||
        !reader.readF32(target.position.z) || !reader.readF32(target.rotation.x) ||
        !reader.readF32(target.rotation.y) || !reader.readF32(target.rotation.z) ||
        !reader.readF32(target.rotation.w) || !reader.readF32(target.positionWeight) ||
        !reader.readF32(target.rotationWeight)) {
        return false;
    }
    target.space = static_cast<AnimationIKSpace>(space);
    target.entity = PersistentId(entity);
    return true;
}

std::vector<std::byte> encodeAnimationIKMetadata(std::span<const SceneAnimationIKRecord> iks) {
    if (iks.empty()) {
        return {};
    }
    if (iks.size() > kMaxMetadataEntries) {
        return {};
    }
    std::vector<std::byte> result;
    appendU32(result, kAnimationIKMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(iks.size()));
    for (const SceneAnimationIKRecord& record : iks) {
        if (record.hasRig && record.rig.bones.size() > kMaxMetadataEntries) {
            return {};
        }
        appendU64(result, record.entity.value);
        std::uint8_t flags = 0;
        if (record.hasRig) {
            flags |= kAnimationIKRig;
        }
        if (record.hasFoot) {
            flags |= kAnimationIKFoot;
        }
        if (record.hasHand) {
            flags |= kAnimationIKHand;
        }
        if (record.hasLookAt) {
            flags |= kAnimationIKLookAt;
        }
        appendU8(result, flags);
        if (record.hasRig) {
            appendU32(result, static_cast<std::uint32_t>(record.rig.bones.size()));
            for (const AnimationBoneBinding& binding : record.rig.bones) {
                appendU8(result, static_cast<std::uint8_t>(binding.role));
                appendString(result, binding.bone);
            }
        }
        if (record.hasFoot) {
            appendU8(result, record.foot.enabled ? 1u : 0u);
            appendU8(result, record.foot.useGroundQuery ? 1u : 0u);
            appendAnimationIKTarget(result, record.foot.left);
            appendAnimationIKTarget(result, record.foot.right);
            appendU32(result, record.foot.groundLayerMask);
            appendF32(result, record.foot.maxStepHeight);
            appendF32(result, record.foot.footOffset);
            appendF32(result, record.foot.hipOffset);
            appendF32(result, record.foot.weight);
        }
        if (record.hasHand) {
            appendU8(result, record.hand.enabled ? 1u : 0u);
            appendAnimationIKTarget(result, record.hand.left);
            appendAnimationIKTarget(result, record.hand.right);
            appendF32(result, record.hand.weight);
        }
        if (record.hasLookAt) {
            appendU8(result, record.lookAt.enabled ? 1u : 0u);
            appendAnimationIKTarget(result, record.lookAt.target);
            appendF32(result, record.lookAt.bodyWeight);
            appendF32(result, record.lookAt.headWeight);
            appendF32(result, record.lookAt.eyesWeight);
            appendF32(result, record.lookAt.clampWeight);
            appendF32(result, record.lookAt.maxYawDegrees);
            appendF32(result, record.lookAt.maxPitchDegrees);
        }
    }
    return result;
}

bool decodeAnimationIKMetadata(std::span<const std::byte> metadata,
                               std::vector<SceneAnimationIKRecord>& out, std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    ByteReader reader{metadata};
    std::uint32_t version = 0;
    std::uint32_t count = 0;
    if (!reader.readU32(version) || version != kAnimationIKMetadataVersion ||
        !reader.readU32(count) || count > kMaxMetadataEntries) {
        return fail(error, "unsupported animation IK metadata");
    }
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneAnimationIKRecord record;
        std::uint64_t entity = 0;
        std::uint8_t flags = 0;
        if (!reader.readU64(entity) || !reader.readU8(flags) ||
            (flags & static_cast<std::uint8_t>(~kAnimationIKAll)) != 0) {
            return fail(error, "animation IK metadata is malformed");
        }
        record.entity = PersistentId(entity);
        if ((flags & kAnimationIKRig) != 0) {
            std::uint32_t boneCount = 0;
            if (!reader.readU32(boneCount) || boneCount > kMaxMetadataEntries) {
                return fail(error, "animation IK metadata is malformed");
            }
            record.hasRig = true;
            record.rig.bones.reserve(boneCount);
            for (std::uint32_t boneIndex = 0; boneIndex < boneCount; ++boneIndex) {
                std::uint8_t role = 0;
                AnimationBoneBinding binding;
                if (!reader.readU8(role) ||
                    role > static_cast<std::uint8_t>(AnimationBoneRole::RightEye) ||
                    !reader.readString(binding.bone)) {
                    return fail(error, "animation IK rig metadata is malformed");
                }
                binding.role = static_cast<AnimationBoneRole>(role);
                record.rig.bones.push_back(std::move(binding));
            }
        }
        if ((flags & kAnimationIKFoot) != 0) {
            std::uint8_t enabled = 0;
            std::uint8_t useGroundQuery = 0;
            if (!reader.readU8(enabled) || !reader.readU8(useGroundQuery) ||
                !readAnimationIKTarget(reader, record.foot.left) ||
                !readAnimationIKTarget(reader, record.foot.right) ||
                !reader.readU32(record.foot.groundLayerMask) ||
                !reader.readF32(record.foot.maxStepHeight) ||
                !reader.readF32(record.foot.footOffset) || !reader.readF32(record.foot.hipOffset) ||
                !reader.readF32(record.foot.weight)) {
                return fail(error, "animation IK foot metadata is malformed");
            }
            record.hasFoot = true;
            record.foot.enabled = enabled != 0;
            record.foot.useGroundQuery = useGroundQuery != 0;
        }
        if ((flags & kAnimationIKHand) != 0) {
            std::uint8_t enabled = 0;
            if (!reader.readU8(enabled) || !readAnimationIKTarget(reader, record.hand.left) ||
                !readAnimationIKTarget(reader, record.hand.right) ||
                !reader.readF32(record.hand.weight)) {
                return fail(error, "animation IK hand metadata is malformed");
            }
            record.hasHand = true;
            record.hand.enabled = enabled != 0;
        }
        if ((flags & kAnimationIKLookAt) != 0) {
            std::uint8_t enabled = 0;
            if (!reader.readU8(enabled) || !readAnimationIKTarget(reader, record.lookAt.target) ||
                !reader.readF32(record.lookAt.bodyWeight) ||
                !reader.readF32(record.lookAt.headWeight) ||
                !reader.readF32(record.lookAt.eyesWeight) ||
                !reader.readF32(record.lookAt.clampWeight) ||
                !reader.readF32(record.lookAt.maxYawDegrees) ||
                !reader.readF32(record.lookAt.maxPitchDegrees)) {
                return fail(error, "animation IK look-at metadata is malformed");
            }
            record.hasLookAt = true;
            record.lookAt.enabled = enabled != 0;
        }
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "animation IK metadata has trailing bytes");
    }
    return true;
}

std::vector<std::byte> encodeAnimationLODMetadata(std::span<const SceneAnimationLODRecord> lods) {
    if (lods.empty()) {
        return {};
    }
    if (lods.size() > kMaxMetadataEntries) {
        return {};
    }
    std::vector<std::byte> result;
    result.reserve(8 + lods.size() * 27);
    appendU32(result, kAnimationLODMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(lods.size()));
    for (const SceneAnimationLODRecord& record : lods) {
        appendU64(result, record.entity.value);
        appendU8(result, record.lod.enabled ? 1 : 0);
        appendF32(result, record.lod.fullRateDistance);
        appendF32(result, record.lod.halfRateDistance);
        appendF32(result, record.lod.lowRateDistance);
        appendF32(result, record.lod.cullDistance);
        appendU8(result, record.lod.maxUpdateStride);
    }
    return result;
}

bool decodeAnimationLODMetadata(std::span<const std::byte> metadata,
                                std::vector<SceneAnimationLODRecord>& out, std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    if (metadata.size() < 8 || readU32(metadata, 0) != kAnimationLODMetadataVersion) {
        return fail(error, "unsupported animation LOD metadata");
    }
    const std::uint32_t count = readU32(metadata, 4);
    if (count > kMaxMetadataEntries) {
        return fail(error, "animation LOD metadata is malformed");
    }
    ByteReader reader{metadata, 8};
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneAnimationLODRecord record;
        std::uint64_t entity = 0;
        std::uint8_t enabled = 0;
        if (!reader.readU64(entity) || !reader.readU8(enabled) ||
            !reader.readF32(record.lod.fullRateDistance) ||
            !reader.readF32(record.lod.halfRateDistance) ||
            !reader.readF32(record.lod.lowRateDistance) ||
            !reader.readF32(record.lod.cullDistance) ||
            !reader.readU8(record.lod.maxUpdateStride)) {
            return fail(error, "animation LOD metadata is malformed");
        }
        if (enabled > 1 || !std::isfinite(record.lod.fullRateDistance) ||
            !std::isfinite(record.lod.halfRateDistance) ||
            !std::isfinite(record.lod.lowRateDistance) || !std::isfinite(record.lod.cullDistance) ||
            record.lod.fullRateDistance < 0.0f || record.lod.halfRateDistance < 0.0f ||
            record.lod.lowRateDistance < 0.0f || record.lod.cullDistance < 0.0f) {
            return fail(error, "animation LOD metadata is malformed");
        }
        record.entity = PersistentId(entity);
        record.lod.enabled = enabled != 0;
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "animation LOD metadata has trailing bytes");
    }
    return true;
}

bool validSpringBoneSettings(const SpringBoneJointSettings& settings) {
    return std::isfinite(settings.stiffness) && settings.stiffness >= 0.0f &&
           std::isfinite(settings.drag) && settings.drag >= 0.0f &&
           std::isfinite(settings.gravityPower) && settings.gravityPower >= 0.0f &&
           std::isfinite(settings.gravityDir.x) && std::isfinite(settings.gravityDir.y) &&
           std::isfinite(settings.gravityDir.z) && std::isfinite(settings.radius) &&
           settings.radius >= 0.0f && std::isfinite(settings.maxAngleDegrees) &&
           settings.maxAngleDegrees >= 0.0f && settings.maxAngleDegrees <= 180.0f;
}

bool validSpringBoneCollider(const SpringBoneCollider& collider) {
    return std::isfinite(collider.offset.x) && std::isfinite(collider.offset.y) &&
           std::isfinite(collider.offset.z) && std::isfinite(collider.radius) &&
           collider.radius >= 0.0f && std::isfinite(collider.height) && collider.height >= 0.0f;
}

std::vector<std::byte>
encodeSpringBoneMetadata(std::span<const SceneSpringBoneRecord> springBones) {
    if (springBones.empty()) {
        return {};
    }
    if (springBones.size() > kMaxMetadataEntries) {
        return {};
    }
    for (const SceneSpringBoneRecord& record : springBones) {
        if (!record.entity.valid() || record.springBone.updateStride == 0 ||
            record.springBone.joints.size() > kMaxMetadataEntries ||
            record.springBone.settings.size() > kMaxMetadataEntries ||
            record.springBone.colliders.size() > kMaxMetadataEntries) {
            return {};
        }
        for (const SpringBoneJointSettings& settings : record.springBone.settings) {
            if (!validSpringBoneSettings(settings)) {
                return {};
            }
        }
        for (const SpringBoneCollider& collider : record.springBone.colliders) {
            if (!validSpringBoneCollider(collider)) {
                return {};
            }
        }
    }

    std::vector<std::byte> result;
    result.reserve(8 + springBones.size() * 32);
    appendU32(result, kSpringBoneMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(springBones.size()));
    for (const SceneSpringBoneRecord& record : springBones) {
        const SpringBone& springBone = record.springBone;
        appendU64(result, record.entity.value);
        appendU8(result, springBone.enabled ? 1 : 0);
        appendU8(result, springBone.updateStride);
        appendU32(result, static_cast<std::uint32_t>(springBone.joints.size()));
        for (const PersistentId joint : springBone.joints) {
            appendU64(result, joint.value);
        }
        appendU32(result, static_cast<std::uint32_t>(springBone.settings.size()));
        for (const SpringBoneJointSettings& settings : springBone.settings) {
            appendF32(result, settings.stiffness);
            appendF32(result, settings.drag);
            appendF32(result, settings.gravityPower);
            appendF32(result, settings.gravityDir.x);
            appendF32(result, settings.gravityDir.y);
            appendF32(result, settings.gravityDir.z);
            appendF32(result, settings.radius);
            appendF32(result, settings.maxAngleDegrees);
        }
        appendU32(result, static_cast<std::uint32_t>(springBone.colliders.size()));
        for (const SpringBoneCollider& collider : springBone.colliders) {
            appendU64(result, collider.entity.value);
            appendF32(result, collider.offset.x);
            appendF32(result, collider.offset.y);
            appendF32(result, collider.offset.z);
            appendF32(result, collider.radius);
            appendF32(result, collider.height);
        }
    }
    return result;
}

bool decodeSpringBoneMetadata(std::span<const std::byte> metadata,
                              std::vector<SceneSpringBoneRecord>& out, std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    if (metadata.size() < 8 || readU32(metadata, 0) != kSpringBoneMetadataVersion) {
        return fail(error, "unsupported spring bone metadata");
    }
    const std::uint32_t count = readU32(metadata, 4);
    if (count > kMaxMetadataEntries) {
        return fail(error, "spring bone metadata is malformed");
    }

    ByteReader reader{metadata, 8};
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneSpringBoneRecord record;
        std::uint64_t entity = 0;
        std::uint8_t enabled = 0;
        std::uint8_t updateStride = 0;
        std::uint32_t jointCount = 0;
        if (!reader.readU64(entity) || !reader.readU8(enabled) || !reader.readU8(updateStride) ||
            enabled > 1 || updateStride == 0 || !reader.readU32(jointCount) ||
            jointCount > kMaxMetadataEntries) {
            return fail(error, "spring bone metadata is malformed");
        }
        record.entity = PersistentId(entity);
        record.springBone.enabled = enabled != 0;
        record.springBone.updateStride = updateStride;
        record.springBone.joints.reserve(jointCount);
        for (std::uint32_t jointIndex = 0; jointIndex < jointCount; ++jointIndex) {
            std::uint64_t joint = 0;
            if (!reader.readU64(joint)) {
                return fail(error, "spring bone joints are malformed");
            }
            record.springBone.joints.push_back(PersistentId(joint));
        }

        std::uint32_t settingsCount = 0;
        if (!reader.readU32(settingsCount) || settingsCount > kMaxMetadataEntries) {
            return fail(error, "spring bone settings are malformed");
        }
        record.springBone.settings.reserve(settingsCount);
        for (std::uint32_t settingsIndex = 0; settingsIndex < settingsCount; ++settingsIndex) {
            SpringBoneJointSettings settings;
            if (!reader.readF32(settings.stiffness) || !reader.readF32(settings.drag) ||
                !reader.readF32(settings.gravityPower) || !reader.readF32(settings.gravityDir.x) ||
                !reader.readF32(settings.gravityDir.y) || !reader.readF32(settings.gravityDir.z) ||
                !reader.readF32(settings.radius) || !reader.readF32(settings.maxAngleDegrees) ||
                !validSpringBoneSettings(settings)) {
                return fail(error, "spring bone settings are malformed");
            }
            record.springBone.settings.push_back(settings);
        }

        std::uint32_t colliderCount = 0;
        if (!reader.readU32(colliderCount) || colliderCount > kMaxMetadataEntries) {
            return fail(error, "spring bone colliders are malformed");
        }
        record.springBone.colliders.reserve(colliderCount);
        for (std::uint32_t colliderIndex = 0; colliderIndex < colliderCount; ++colliderIndex) {
            std::uint64_t colliderEntity = 0;
            SpringBoneCollider collider;
            if (!reader.readU64(colliderEntity) || !reader.readF32(collider.offset.x) ||
                !reader.readF32(collider.offset.y) || !reader.readF32(collider.offset.z) ||
                !reader.readF32(collider.radius) || !reader.readF32(collider.height) ||
                !validSpringBoneCollider(collider)) {
                return fail(error, "spring bone colliders are malformed");
            }
            collider.entity = PersistentId(colliderEntity);
            record.springBone.colliders.push_back(collider);
        }
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "spring bone metadata has trailing bytes");
    }
    return true;
}

bool validSoftBody(const SoftBody& body) {
    return std::isfinite(body.gravityFactor) && std::isfinite(body.pressure) &&
           std::isfinite(body.friction) && std::isfinite(body.restitution) &&
           std::isfinite(body.vertexRadius) && body.friction >= 0.0f && body.restitution >= 0.0f &&
           body.vertexRadius >= 0.0f && body.iterations != 0;
}

std::vector<std::byte> encodeSoftBodyMetadata(std::span<const SceneSoftBodyRecord> softBodies) {
    if (softBodies.empty()) {
        return {};
    }
    if (softBodies.size() > kMaxMetadataEntries) {
        return {};
    }
    for (const SceneSoftBodyRecord& record : softBodies) {
        if (!record.entity.valid() || !validSoftBody(record.softBody)) {
            return {};
        }
    }

    std::vector<std::byte> result;
    result.reserve(8 + softBodies.size() * 57);
    appendU32(result, kSoftBodyMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(softBodies.size()));
    for (const SceneSoftBodyRecord& record : softBodies) {
        const SoftBody& body = record.softBody;
        appendU64(result, record.entity.value);
        for (const std::uint8_t byte : body.cloth.bytes) {
            appendU8(result, byte);
        }
        std::uint8_t flags = 0;
        if (body.enabled) {
            flags |= 1u << 0;
        }
        if (body.doubleSided) {
            flags |= 1u << 1;
        }
        if (body.selfCollision) {
            flags |= 1u << 2;
        }
        appendU8(result, flags);
        appendF32(result, body.gravityFactor);
        appendF32(result, body.pressure);
        appendF32(result, body.friction);
        appendF32(result, body.restitution);
        appendF32(result, body.vertexRadius);
        appendU32(result, body.iterations);
        appendU32(result, body.layer);
        appendU32(result, body.mask);
    }
    return result;
}

bool decodeSoftBodyMetadata(std::span<const std::byte> metadata,
                            std::vector<SceneSoftBodyRecord>& out, std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    if (metadata.size() < 8 || readU32(metadata, 0) != kSoftBodyMetadataVersion) {
        return fail(error, "unsupported soft body metadata");
    }
    const std::uint32_t count = readU32(metadata, 4);
    if (count > kMaxMetadataEntries) {
        return fail(error, "soft body metadata is malformed");
    }

    ByteReader reader{metadata, 8};
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneSoftBodyRecord record;
        std::uint64_t entity = 0;
        std::uint8_t flags = 0;
        if (!reader.readU64(entity)) {
            return fail(error, "soft body metadata is malformed");
        }
        for (std::uint8_t& byte : record.softBody.cloth.bytes) {
            if (!reader.readU8(byte)) {
                return fail(error, "soft body cloth guid is malformed");
            }
        }
        if (!reader.readU8(flags) || (flags & ~0x7u) != 0 ||
            !reader.readF32(record.softBody.gravityFactor) ||
            !reader.readF32(record.softBody.pressure) ||
            !reader.readF32(record.softBody.friction) ||
            !reader.readF32(record.softBody.restitution) ||
            !reader.readF32(record.softBody.vertexRadius) ||
            !reader.readU32(record.softBody.iterations) || !reader.readU32(record.softBody.layer) ||
            !reader.readU32(record.softBody.mask) || !validSoftBody(record.softBody)) {
            return fail(error, "soft body metadata is malformed");
        }
        record.entity = PersistentId(entity);
        record.softBody.enabled = (flags & (1u << 0)) != 0;
        record.softBody.doubleSided = (flags & (1u << 1)) != 0;
        record.softBody.selfCollision = (flags & (1u << 2)) != 0;
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "soft body metadata has trailing bytes");
    }
    return true;
}

std::vector<std::byte>
encodeDestructibleMetadata(std::span<const SceneDestructibleRecord> destructibles) {
    if (destructibles.empty()) {
        return {};
    }
    if (destructibles.size() > kMaxMetadataEntries) {
        return {};
    }
    for (const SceneDestructibleRecord& record : destructibles) {
        const Destructible& value = record.destructible;
        if (!record.entity.valid() || !std::isfinite(value.health) ||
            !std::isfinite(value.impactThreshold) || !std::isfinite(value.debrisLifetime) ||
            value.health < 0.0F || value.impactThreshold < 0.0F || value.debrisLifetime < 0.0F ||
            value.maxChunks == 0U || value.maxChunks > 64U ||
            value.detachableParts.size() > kMaxDestructibleParts ||
            value.kind > DestructionKind::Character) {
            return {};
        }
    }

    std::vector<std::byte> result;
    result.reserve(8 + destructibles.size() * 48);
    appendU32(result, kDestructibleMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(destructibles.size()));
    for (const SceneDestructibleRecord& record : destructibles) {
        const Destructible& value = record.destructible;
        appendU64(result, record.entity.value);
        std::uint8_t flags = value.enabled ? 1u : 0u;
        if (value.kind == DestructionKind::Character) {
            flags |= 1u << 1;
        }
        appendU8(result, flags);
        for (const std::uint8_t byte : value.fracture.bytes) {
            appendU8(result, byte);
        }
        appendF32(result, value.health);
        appendF32(result, value.impactThreshold);
        appendF32(result, value.debrisLifetime);
        appendU32(result, value.maxChunks);
        appendU32(result, static_cast<std::uint32_t>(value.detachableParts.size()));
        for (const PersistentId part : value.detachableParts) {
            appendU64(result, part.value);
        }
    }
    return result;
}

bool decodeDestructibleMetadata(std::span<const std::byte> metadata,
                                std::vector<SceneDestructibleRecord>& out,
                                std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    if (metadata.size() < 8 || readU32(metadata, 0) != kDestructibleMetadataVersion) {
        return fail(error, "unsupported destructible metadata");
    }
    const std::uint32_t count = readU32(metadata, 4);
    if (count > kMaxMetadataEntries) {
        return fail(error, "destructible metadata is malformed");
    }

    ByteReader reader{metadata, 8};
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneDestructibleRecord record;
        std::uint64_t entity = 0;
        std::uint8_t flags = 0;
        std::uint32_t partCount = 0;
        if (!reader.readU64(entity) || !reader.readU8(flags) || (flags & ~0x3u) != 0) {
            return fail(error, "destructible metadata is malformed");
        }
        record.entity = PersistentId(entity);
        if (reader.remaining() < record.destructible.fracture.bytes.size()) {
            return fail(error, "destructible fracture guid is malformed");
        }
        for (std::uint8_t& byte : record.destructible.fracture.bytes) {
            byte = std::to_integer<std::uint8_t>(metadata[reader.offset++]);
        }
        if (!reader.readF32(record.destructible.health) ||
            !reader.readF32(record.destructible.impactThreshold) ||
            !reader.readF32(record.destructible.debrisLifetime) ||
            !reader.readU32(record.destructible.maxChunks) || !reader.readU32(partCount) ||
            partCount > kMaxDestructibleParts || !std::isfinite(record.destructible.health) ||
            !std::isfinite(record.destructible.impactThreshold) ||
            !std::isfinite(record.destructible.debrisLifetime) ||
            record.destructible.health < 0.0F || record.destructible.impactThreshold < 0.0F ||
            record.destructible.debrisLifetime < 0.0F ||
            record.destructible.maxChunks == 0U || record.destructible.maxChunks > 64U) {
            return fail(error, "destructible metadata is malformed");
        }
        record.destructible.enabled = (flags & 1u) != 0;
        record.destructible.kind =
            (flags & (1u << 1)) != 0 ? DestructionKind::Character : DestructionKind::Fracture;
        record.destructible.detachableParts.reserve(partCount);
        for (std::uint32_t partIndex = 0; partIndex < partCount; ++partIndex) {
            std::uint64_t part = 0;
            if (!reader.readU64(part)) {
                return fail(error, "destructible parts are malformed");
            }
            record.destructible.detachableParts.push_back(PersistentId(part));
        }
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "destructible metadata has trailing bytes");
    }
    return true;
}

std::vector<std::byte> encodeVideoPlayerMetadata(std::span<const SceneVideoPlayerRecord> players) {
    if (players.empty()) {
        return {};
    }
    if (players.size() > std::numeric_limits<std::uint32_t>::max()) {
        return {};
    }
    for (const SceneVideoPlayerRecord& record : players) {
        if (record.player.assetPath.size() >
                static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()) ||
            record.player.subtitlePath.size() >
                static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
            return {};
        }
    }

    std::vector<std::byte> result;
    result.reserve(8 + players.size() * 64);
    appendU32(result, kVideoPlayerMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(players.size()));
    for (const SceneVideoPlayerRecord& record : players) {
        const VideoPlayer& player = record.player;
        appendU64(result, record.entity.value);
        for (const std::uint8_t byte : player.clip.bytes) {
            appendU8(result, byte);
        }
        appendU8(result, player.playOnAwake ? 1 : 0);
        appendU8(result, player.paused ? 1 : 0);
        appendU8(result, player.loop ? 1 : 0);
        appendU8(result, player.muted ? 1 : 0);
        appendU8(result, player.muteEmbeddedAudio ? 1 : 0);
        appendF32(result, player.volume);
        appendF32(result, player.playbackSpeed);
        appendU32(result, static_cast<std::uint32_t>(player.renderMode));
        appendU32(result, static_cast<std::uint32_t>(player.aspectMode));
        appendF32(result, player.surfaceSize.x);
        appendF32(result, player.surfaceSize.y);
        appendU8(result, player.doubleSided ? 1 : 0);
        appendU8(result, player.receiveScenePostProcess ? 1 : 0);
        appendU32(result, static_cast<std::uint32_t>(player.sortingLayer));
        appendU32(result, static_cast<std::uint32_t>(player.sortingOrder));
        appendU32(result, static_cast<std::uint32_t>(player.rendererPriority));
        appendU8(result, player.subtitlesEnabled ? 1 : 0);
        appendString(result, player.assetPath);
        appendString(result, player.subtitlePath);
    }
    return result;
}

bool decodeVideoPlayerMetadata(std::span<const std::byte> metadata,
                               std::vector<SceneVideoPlayerRecord>& out, std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    if (metadata.size() < 8 || readU32(metadata, 0) != kVideoPlayerMetadataVersion) {
        return fail(error, "unsupported video player metadata");
    }
    const std::uint32_t count = readU32(metadata, 4);
    if (count > kMaxMetadataEntries) {
        return fail(error, "video player metadata is malformed");
    }

    ByteReader reader{metadata, 8};
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneVideoPlayerRecord record;
        std::uint64_t entity = 0;
        if (!reader.readU64(entity)) {
            return fail(error, "video player metadata is malformed");
        }
        record.entity = PersistentId(entity);
        if (reader.remaining() < record.player.clip.bytes.size()) {
            return fail(error, "video player metadata is malformed");
        }
        for (std::uint8_t& byte : record.player.clip.bytes) {
            byte = std::to_integer<std::uint8_t>(metadata[reader.offset++]);
        }

        std::uint8_t playOnAwake = 0;
        std::uint8_t paused = 0;
        std::uint8_t loop = 0;
        std::uint8_t muted = 0;
        std::uint8_t muteEmbeddedAudio = 0;
        std::uint32_t renderMode = 0;
        std::uint32_t aspectMode = 0;
        std::uint8_t doubleSided = 0;
        std::uint8_t receivePostProcess = 0;
        std::uint32_t sortingLayer = 0;
        std::uint32_t sortingOrder = 0;
        std::uint32_t rendererPriority = 0;
        std::uint8_t subtitlesEnabled = 0;
        if (!reader.readU8(playOnAwake) || !reader.readU8(paused) || !reader.readU8(loop) ||
            !reader.readU8(muted) || !reader.readU8(muteEmbeddedAudio) ||
            !reader.readF32(record.player.volume) || !reader.readF32(record.player.playbackSpeed) ||
            !reader.readU32(renderMode) || !reader.readU32(aspectMode) ||
            !reader.readF32(record.player.surfaceSize.x) ||
            !reader.readF32(record.player.surfaceSize.y) || !reader.readU8(doubleSided) ||
            !reader.readU8(receivePostProcess) || !reader.readU32(sortingLayer) ||
            !reader.readU32(sortingOrder) || !reader.readU32(rendererPriority) ||
            !reader.readU8(subtitlesEnabled) || !reader.readString(record.player.assetPath) ||
            !reader.readString(record.player.subtitlePath)) {
            return fail(error, "video player metadata is malformed");
        }
        if (renderMode > static_cast<std::uint32_t>(VideoRenderMode::Surface) ||
            aspectMode > static_cast<std::uint32_t>(VideoAspectMode::Stretch)) {
            return fail(error, "video player metadata has an invalid mode");
        }

        record.player.playOnAwake = playOnAwake != 0;
        record.player.paused = paused != 0;
        record.player.loop = loop != 0;
        record.player.muted = muted != 0;
        record.player.muteEmbeddedAudio = muteEmbeddedAudio != 0;
        record.player.renderMode = static_cast<VideoRenderMode>(renderMode);
        record.player.aspectMode = static_cast<VideoAspectMode>(aspectMode);
        record.player.doubleSided = doubleSided != 0;
        record.player.receiveScenePostProcess = receivePostProcess != 0;
        record.player.sortingLayer = static_cast<std::int32_t>(sortingLayer);
        record.player.sortingOrder = static_cast<std::int32_t>(sortingOrder);
        record.player.rendererPriority = static_cast<std::int32_t>(rendererPriority);
        record.player.subtitlesEnabled = subtitlesEnabled != 0;
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "video player metadata has trailing bytes");
    }
    return true;
}

std::vector<std::byte>
encodeTimelinePlayerConfigMetadata(std::span<const SceneTimelinePlayerConfigRecord> configs) {
    if (configs.empty()) {
        return {};
    }
    if (configs.size() > std::numeric_limits<std::uint32_t>::max()) {
        return {};
    }
    for (const SceneTimelinePlayerConfigRecord& record : configs) {
        if (record.config.bindings.size() > kMaxMetadataEntries) {
            return {};
        }
    }

    std::vector<std::byte> result;
    result.reserve(8 + configs.size() * 48);
    appendU32(result, kTimelinePlayerConfigMetadataVersion);
    appendU32(result, static_cast<std::uint32_t>(configs.size()));
    for (const SceneTimelinePlayerConfigRecord& record : configs) {
        const TimelinePlayerConfig& config = record.config;
        appendU64(result, record.entity.value);
        for (const std::uint8_t byte : config.asset.bytes) {
            appendU8(result, byte);
        }
        appendU8(result, config.loop ? 1u : 0u);
        appendF32(result, config.speed);
        appendF64(result, config.startTime);
        appendU32(result, static_cast<std::uint32_t>(config.bindings.size()));
        for (const PersistentId binding : config.bindings) {
            appendU64(result, binding.value);
        }
    }
    return result;
}

bool decodeTimelinePlayerConfigMetadata(std::span<const std::byte> metadata,
                                        std::vector<SceneTimelinePlayerConfigRecord>& out,
                                        std::string* error) {
    out.clear();
    if (metadata.empty()) {
        return true;
    }
    if (metadata.size() < 8 || readU32(metadata, 0) != kTimelinePlayerConfigMetadataVersion) {
        return fail(error, "unsupported timeline player config metadata");
    }
    const std::uint32_t count = readU32(metadata, 4);
    if (count > kMaxMetadataEntries) {
        return fail(error, "timeline player config metadata is malformed");
    }

    ByteReader reader{metadata, 8};
    out.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        SceneTimelinePlayerConfigRecord record;
        std::uint64_t entity = 0;
        if (!reader.readU64(entity)) {
            return fail(error, "timeline player config metadata is malformed");
        }
        record.entity = PersistentId(entity);
        if (reader.remaining() < record.config.asset.bytes.size()) {
            return fail(error, "timeline player config metadata is malformed");
        }
        for (std::uint8_t& byte : record.config.asset.bytes) {
            byte = std::to_integer<std::uint8_t>(metadata[reader.offset++]);
        }
        std::uint8_t loop = 0;
        std::uint32_t bindingCount = 0;
        if (!reader.readU8(loop) || !reader.readF32(record.config.speed) ||
            !reader.readF64(record.config.startTime) || !reader.readU32(bindingCount) ||
            bindingCount > kMaxMetadataEntries) {
            return fail(error, "timeline player config metadata is malformed");
        }
        record.config.loop = loop != 0;
        record.config.bindings.reserve(bindingCount);
        for (std::uint32_t bindingIndex = 0; bindingIndex < bindingCount; ++bindingIndex) {
            std::uint64_t binding = 0;
            if (!reader.readU64(binding)) {
                return fail(error, "timeline player config metadata is malformed");
            }
            record.config.bindings.push_back(PersistentId(binding));
        }
        out.push_back(std::move(record));
    }
    if (!reader.valid() || reader.remaining() != 0) {
        return fail(error, "timeline player config metadata has trailing bytes");
    }
    return true;
}

std::vector<std::byte>
encodeSceneMetadata(std::span<const ScenePrefabSourceRecord> prefabs,
                    std::span<const SceneVfxEmitterRecord> emitters,
                    std::span<const SceneAnimationBlendTreeRecord> blendTrees,
                    std::span<const SceneAnimationIKRecord> iks,
                    std::span<const SceneAnimationLODRecord> lods,
                    std::span<const SceneSpringBoneRecord> springBones,
                    std::span<const SceneSoftBodyRecord> softBodies,
                    std::span<const SceneDestructibleRecord> destructibles,
                    std::span<const SceneVideoPlayerRecord> videoPlayers,
                    std::span<const SceneTimelinePlayerConfigRecord> timelineConfigs,
                    std::span<const SceneAnimationGraphRecord> animationGraphs,
                    std::span<const SceneAnimatorControllerRecord> animatorControllers,
                    std::span<const SceneMaterialPropertyBlockRecord> materialPropertyBlocks) {
    const std::vector<std::byte> prefabBytes = encodePrefabSourceMetadata(prefabs);
    const std::vector<std::byte> vfxBytes = encodeVfxEmitterMetadata(emitters);
    const std::vector<std::byte> materialPropertyBytes =
        encodeMaterialPropertyBlockMetadata(materialPropertyBlocks);
    const std::vector<std::byte> blendTreeBytes = encodeAnimationBlendTreeMetadata(blendTrees);
    const std::vector<std::byte> ikBytes = encodeAnimationIKMetadata(iks);
    const std::vector<std::byte> lodBytes = encodeAnimationLODMetadata(lods);
    const std::vector<std::byte> springBoneBytes = encodeSpringBoneMetadata(springBones);
    const std::vector<std::byte> softBodyBytes = encodeSoftBodyMetadata(softBodies);
    const std::vector<std::byte> destructibleBytes = encodeDestructibleMetadata(destructibles);
    const std::vector<std::byte> videoBytes = encodeVideoPlayerMetadata(videoPlayers);
    const std::vector<std::byte> timelineBytes =
        encodeTimelinePlayerConfigMetadata(timelineConfigs);
    const std::vector<std::byte> animationGraphBytes =
        encodeAnimationGraphMetadata(animationGraphs);
    const std::vector<std::byte> animatorControllerBytes =
        encodeAnimatorControllerMetadata(animatorControllers);
    if (prefabBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        vfxBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        blendTreeBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        ikBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        lodBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        springBoneBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        softBodyBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        destructibleBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        videoBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        timelineBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        animationGraphBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        animatorControllerBytes.size() > std::numeric_limits<std::uint32_t>::max() ||
        materialPropertyBytes.size() > std::numeric_limits<std::uint32_t>::max()) {
        return {};
    }
    if ((!animationGraphs.empty() && animationGraphBytes.empty()) ||
        (!animatorControllers.empty() && animatorControllerBytes.empty()) ||
        (!materialPropertyBlocks.empty() && materialPropertyBytes.empty()) ||
        (!softBodies.empty() && softBodyBytes.empty()) ||
        (!destructibles.empty() && destructibleBytes.empty())) {
        return {};
    }
    if (!materialPropertyBytes.empty()) {
        std::vector<std::byte> result(
            kSceneMetadataHeaderSizeV9 + prefabBytes.size() + vfxBytes.size() +
                blendTreeBytes.size() + ikBytes.size() + lodBytes.size() + videoBytes.size() +
                springBoneBytes.size() + softBodyBytes.size() + destructibleBytes.size() +
                timelineBytes.size() +
                animationGraphBytes.size() + animatorControllerBytes.size() +
                materialPropertyBytes.size(),
            std::byte{0});
        writeU32(result, 0, kSceneMetadataMagic);
        writeU32(result, 4, kSceneMetadataVersionMaterialProperty);
        writeU32(result, 8, static_cast<std::uint32_t>(prefabBytes.size()));
        writeU32(result, 12, static_cast<std::uint32_t>(vfxBytes.size()));
        writeU32(result, 16, static_cast<std::uint32_t>(blendTreeBytes.size()));
        writeU32(result, 20, static_cast<std::uint32_t>(ikBytes.size()));
        writeU32(result, 24, static_cast<std::uint32_t>(lodBytes.size()));
        writeU32(result, 28, static_cast<std::uint32_t>(videoBytes.size()));
        writeU32(result, 32, static_cast<std::uint32_t>(springBoneBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataSoftBodySizeOffset),
                 static_cast<std::uint32_t>(softBodyBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataDestructibleSizeOffset),
                 static_cast<std::uint32_t>(destructibleBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataTimelineSizeOffset),
                 static_cast<std::uint32_t>(timelineBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataAnimationGraphSizeOffset),
                 static_cast<std::uint32_t>(animationGraphBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataAnimatorControllerSizeOffset),
                 static_cast<std::uint32_t>(animatorControllerBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataMaterialPropertySizeOffset),
                 static_cast<std::uint32_t>(materialPropertyBytes.size()));
        std::size_t offset = kSceneMetadataHeaderSizeV9;
        for (const std::vector<std::byte>* section :
             {&prefabBytes, &vfxBytes, &blendTreeBytes, &ikBytes, &lodBytes, &videoBytes,
              &springBoneBytes, &softBodyBytes, &destructibleBytes, &timelineBytes,
              &animationGraphBytes,
              &animatorControllerBytes, &materialPropertyBytes}) {
            if (!section->empty()) {
                std::copy(section->begin(), section->end(), result.begin() + offset);
                offset += section->size();
            }
        }
        return result;
    }
    if (!animationGraphBytes.empty() || !animatorControllerBytes.empty()) {
        std::vector<std::byte> result(
            kSceneMetadataHeaderSizeV8 + prefabBytes.size() + vfxBytes.size() +
                blendTreeBytes.size() + ikBytes.size() + lodBytes.size() + videoBytes.size() +
                springBoneBytes.size() + softBodyBytes.size() + destructibleBytes.size() +
                timelineBytes.size() +
                animationGraphBytes.size() + animatorControllerBytes.size(),
            std::byte{0});
        writeU32(result, 0, kSceneMetadataMagic);
        writeU32(result, 4, kSceneMetadataVersionAnimationGraph);
        writeU32(result, 8, static_cast<std::uint32_t>(prefabBytes.size()));
        writeU32(result, 12, static_cast<std::uint32_t>(vfxBytes.size()));
        writeU32(result, 16, static_cast<std::uint32_t>(blendTreeBytes.size()));
        writeU32(result, 20, static_cast<std::uint32_t>(ikBytes.size()));
        writeU32(result, 24, static_cast<std::uint32_t>(lodBytes.size()));
        writeU32(result, 28, static_cast<std::uint32_t>(videoBytes.size()));
        writeU32(result, 32, static_cast<std::uint32_t>(springBoneBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataSoftBodySizeOffset),
                 static_cast<std::uint32_t>(softBodyBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataDestructibleSizeOffset),
                 static_cast<std::uint32_t>(destructibleBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataTimelineSizeOffset),
                 static_cast<std::uint32_t>(timelineBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataAnimationGraphSizeOffset),
                 static_cast<std::uint32_t>(animationGraphBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataAnimatorControllerSizeOffset),
                 static_cast<std::uint32_t>(animatorControllerBytes.size()));
        std::size_t offset = kSceneMetadataHeaderSizeV8;
        for (const std::vector<std::byte>* section :
             {&prefabBytes, &vfxBytes, &blendTreeBytes, &ikBytes, &lodBytes, &videoBytes,
              &springBoneBytes, &softBodyBytes, &destructibleBytes, &timelineBytes,
              &animationGraphBytes,
              &animatorControllerBytes}) {
            if (!section->empty()) {
                std::copy(section->begin(), section->end(), result.begin() + offset);
                offset += section->size();
            }
        }
        return result;
    }
    if (!timelineBytes.empty()) {
        std::vector<std::byte> result(
            kSceneMetadataHeaderSizeV7 + prefabBytes.size() + vfxBytes.size() +
                blendTreeBytes.size() + ikBytes.size() + lodBytes.size() + videoBytes.size() +
                springBoneBytes.size() + softBodyBytes.size() + destructibleBytes.size() +
                timelineBytes.size(),
            std::byte{0});
        writeU32(result, 0, kSceneMetadataMagic);
        writeU32(result, 4, kSceneMetadataVersionTimeline);
        writeU32(result, 8, static_cast<std::uint32_t>(prefabBytes.size()));
        writeU32(result, 12, static_cast<std::uint32_t>(vfxBytes.size()));
        writeU32(result, 16, static_cast<std::uint32_t>(blendTreeBytes.size()));
        writeU32(result, 20, static_cast<std::uint32_t>(ikBytes.size()));
        writeU32(result, 24, static_cast<std::uint32_t>(lodBytes.size()));
        writeU32(result, 28, static_cast<std::uint32_t>(videoBytes.size()));
        writeU32(result, 32, static_cast<std::uint32_t>(springBoneBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataSoftBodySizeOffset),
                 static_cast<std::uint32_t>(softBodyBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataDestructibleSizeOffset),
                 static_cast<std::uint32_t>(destructibleBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataTimelineSizeOffset),
                 static_cast<std::uint32_t>(timelineBytes.size()));
        std::size_t offset = kSceneMetadataHeaderSizeV7;
        for (const std::vector<std::byte>* section :
             {&prefabBytes, &vfxBytes, &blendTreeBytes, &ikBytes, &lodBytes, &videoBytes,
              &springBoneBytes, &softBodyBytes, &destructibleBytes, &timelineBytes}) {
            if (!section->empty()) {
                std::copy(section->begin(), section->end(), result.begin() + offset);
                offset += section->size();
            }
        }
        return result;
    }
    if (!springBoneBytes.empty() || !softBodyBytes.empty() || !destructibleBytes.empty()) {
        std::vector<std::byte> result(kSceneMetadataHeaderSizeV6 + prefabBytes.size() +
                                          vfxBytes.size() + blendTreeBytes.size() + ikBytes.size() +
                                          lodBytes.size() + springBoneBytes.size() +
                                          softBodyBytes.size() + destructibleBytes.size() +
                                          videoBytes.size(),
                                      std::byte{0});
        writeU32(result, 0, kSceneMetadataMagic);
        writeU32(result, 4, kSceneMetadataVersionSpringBone);
        writeU32(result, 8, static_cast<std::uint32_t>(prefabBytes.size()));
        writeU32(result, 12, static_cast<std::uint32_t>(vfxBytes.size()));
        writeU32(result, 16, static_cast<std::uint32_t>(blendTreeBytes.size()));
        writeU32(result, 20, static_cast<std::uint32_t>(ikBytes.size()));
        writeU32(result, 24, static_cast<std::uint32_t>(lodBytes.size()));
        writeU32(result, 28, static_cast<std::uint32_t>(videoBytes.size()));
        writeU32(result, 32, static_cast<std::uint32_t>(springBoneBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataSoftBodySizeOffset),
                 static_cast<std::uint32_t>(softBodyBytes.size()));
        writeU32(result, static_cast<std::uint32_t>(kSceneMetadataDestructibleSizeOffset),
                 static_cast<std::uint32_t>(destructibleBytes.size()));
        std::size_t offset = kSceneMetadataHeaderSizeV6;
        for (const std::vector<std::byte>* section :
             {&prefabBytes, &vfxBytes, &blendTreeBytes, &ikBytes, &lodBytes, &videoBytes,
              &springBoneBytes, &softBodyBytes, &destructibleBytes}) {
            if (!section->empty()) {
                std::copy(section->begin(), section->end(), result.begin() + offset);
                offset += section->size();
            }
        }
        return result;
    }
    if (!lodBytes.empty()) {
        std::vector<std::byte> result(kSceneMetadataHeaderSizeLOD + prefabBytes.size() +
                                          vfxBytes.size() + blendTreeBytes.size() + ikBytes.size() +
                                          lodBytes.size() + videoBytes.size(),
                                      std::byte{0});
        writeU32(result, 0, kSceneMetadataMagic);
        writeU32(result, 4, kSceneMetadataVersionLOD);
        writeU32(result, 8, static_cast<std::uint32_t>(prefabBytes.size()));
        writeU32(result, 12, static_cast<std::uint32_t>(vfxBytes.size()));
        writeU32(result, 16, static_cast<std::uint32_t>(blendTreeBytes.size()));
        writeU32(result, 20, static_cast<std::uint32_t>(ikBytes.size()));
        writeU32(result, 24, static_cast<std::uint32_t>(lodBytes.size()));
        writeU32(result, 28, static_cast<std::uint32_t>(videoBytes.size()));
        std::size_t offset = kSceneMetadataHeaderSizeLOD;
        for (const std::vector<std::byte>* section :
             {&prefabBytes, &vfxBytes, &blendTreeBytes, &ikBytes, &lodBytes, &videoBytes}) {
            if (!section->empty()) {
                std::copy(section->begin(), section->end(), result.begin() + offset);
                offset += section->size();
            }
        }
        return result;
    }
    if (!videoBytes.empty()) {
        std::vector<std::byte> result(kSceneMetadataHeaderSizeVideo + prefabBytes.size() +
                                          vfxBytes.size() + blendTreeBytes.size() + ikBytes.size() +
                                          videoBytes.size(),
                                      std::byte{0});
        writeU32(result, 0, kSceneMetadataMagic);
        writeU32(result, 4, kSceneMetadataVersionVideo);
        writeU32(result, 8, static_cast<std::uint32_t>(prefabBytes.size()));
        writeU32(result, 12, static_cast<std::uint32_t>(vfxBytes.size()));
        writeU32(result, 16, static_cast<std::uint32_t>(blendTreeBytes.size()));
        writeU32(result, 20, static_cast<std::uint32_t>(ikBytes.size()));
        writeU32(result, 24, static_cast<std::uint32_t>(videoBytes.size()));
        std::size_t offset = kSceneMetadataHeaderSizeVideo;
        for (const std::vector<std::byte>* section :
             {&prefabBytes, &vfxBytes, &blendTreeBytes, &ikBytes, &videoBytes}) {
            if (!section->empty()) {
                std::copy(section->begin(), section->end(), result.begin() + offset);
                offset += section->size();
            }
        }
        return result;
    }
    if (ikBytes.empty()) {
        if (blendTreeBytes.empty()) {
            if (vfxBytes.empty()) {
                return prefabBytes;
            }
            std::vector<std::byte> result(
                kSceneMetadataHeaderSizeV1 + prefabBytes.size() + vfxBytes.size(), std::byte{0});
            writeU32(result, 0, kSceneMetadataMagic);
            writeU32(result, 4, kSceneMetadataVersionLegacy);
            writeU32(result, 8, static_cast<std::uint32_t>(prefabBytes.size()));
            writeU32(result, 12, static_cast<std::uint32_t>(vfxBytes.size()));
            std::size_t offset = kSceneMetadataHeaderSizeV1;
            if (!prefabBytes.empty()) {
                std::copy(prefabBytes.begin(), prefabBytes.end(), result.begin() + offset);
                offset += prefabBytes.size();
            }
            if (!vfxBytes.empty()) {
                std::copy(vfxBytes.begin(), vfxBytes.end(), result.begin() + offset);
            }
            return result;
        }
        std::vector<std::byte> result(kSceneMetadataHeaderSizeV2 + prefabBytes.size() +
                                          vfxBytes.size() + blendTreeBytes.size(),
                                      std::byte{0});
        writeU32(result, 0, kSceneMetadataMagic);
        writeU32(result, 4, kSceneMetadataVersionBlendTree);
        writeU32(result, 8, static_cast<std::uint32_t>(prefabBytes.size()));
        writeU32(result, 12, static_cast<std::uint32_t>(vfxBytes.size()));
        writeU32(result, 16, static_cast<std::uint32_t>(blendTreeBytes.size()));
        std::size_t offset = kSceneMetadataHeaderSizeV2;
        if (!prefabBytes.empty()) {
            std::copy(prefabBytes.begin(), prefabBytes.end(), result.begin() + offset);
            offset += prefabBytes.size();
        }
        if (!vfxBytes.empty()) {
            std::copy(vfxBytes.begin(), vfxBytes.end(), result.begin() + offset);
            offset += vfxBytes.size();
        }
        if (!blendTreeBytes.empty()) {
            std::copy(blendTreeBytes.begin(), blendTreeBytes.end(), result.begin() + offset);
        }
        return result;
    }
    std::vector<std::byte> result(kSceneMetadataHeaderSize + prefabBytes.size() + vfxBytes.size() +
                                      blendTreeBytes.size() + ikBytes.size(),
                                  std::byte{0});
    writeU32(result, 0, kSceneMetadataMagic);
    writeU32(result, 4, kSceneMetadataVersion);
    writeU32(result, 8, static_cast<std::uint32_t>(prefabBytes.size()));
    writeU32(result, 12, static_cast<std::uint32_t>(vfxBytes.size()));
    writeU32(result, 16, static_cast<std::uint32_t>(blendTreeBytes.size()));
    writeU32(result, 20, static_cast<std::uint32_t>(ikBytes.size()));
    std::size_t offset = kSceneMetadataHeaderSize;
    if (!prefabBytes.empty()) {
        std::copy(prefabBytes.begin(), prefabBytes.end(), result.begin() + offset);
        offset += prefabBytes.size();
    }
    if (!vfxBytes.empty()) {
        std::copy(vfxBytes.begin(), vfxBytes.end(), result.begin() + offset);
        offset += vfxBytes.size();
    }
    if (!blendTreeBytes.empty()) {
        std::copy(blendTreeBytes.begin(), blendTreeBytes.end(), result.begin() + offset);
        offset += blendTreeBytes.size();
    }
    if (!ikBytes.empty()) {
        std::copy(ikBytes.begin(), ikBytes.end(), result.begin() + offset);
    }
    return result;
}

bool decodeSceneMetadata(
    std::span<const std::byte> metadata, std::vector<ScenePrefabSourceRecord>& prefabs,
    std::vector<SceneVfxEmitterRecord>& emitters,
    std::vector<SceneMaterialPropertyBlockRecord>& materialPropertyBlocks,
    std::vector<SceneAnimationBlendTreeRecord>& blendTrees,
    std::vector<SceneAnimationGraphRecord>& animationGraphs,
    std::vector<SceneAnimatorControllerRecord>& animatorControllers,
    std::vector<SceneAnimationIKRecord>& iks, std::vector<SceneAnimationLODRecord>& lods,
    std::vector<SceneSpringBoneRecord>& springBones, std::vector<SceneSoftBodyRecord>& softBodies,
    std::vector<SceneDestructibleRecord>& destructibles,
    std::vector<SceneVideoPlayerRecord>& videoPlayers,
    std::vector<SceneTimelinePlayerConfigRecord>& timelineConfigs, std::string* error) {
    prefabs.clear();
    emitters.clear();
    materialPropertyBlocks.clear();
    blendTrees.clear();
    animationGraphs.clear();
    animatorControllers.clear();
    iks.clear();
    lods.clear();
    springBones.clear();
    softBodies.clear();
    destructibles.clear();
    videoPlayers.clear();
    timelineConfigs.clear();
    if (metadata.empty()) {
        return true;
    }
    if (metadata.size() >= 4 && readU32(metadata, 0) == kSceneMetadataMagic) {
        if (metadata.size() < kSceneMetadataHeaderSizeV1) {
            return fail(error, "scene metadata header is truncated");
        }
        const std::uint32_t version = readU32(metadata, 4);
        if (version != kSceneMetadataVersionLegacy && version != kSceneMetadataVersionBlendTree &&
            version != kSceneMetadataVersion && version != kSceneMetadataVersionVideo &&
            version != kSceneMetadataVersionLOD && version != kSceneMetadataVersionSpringBone &&
            version != kSceneMetadataVersionTimeline &&
            version != kSceneMetadataVersionAnimationGraph &&
            version != kSceneMetadataVersionMaterialProperty) {
            return fail(error, "unsupported scene metadata version");
        }
        const bool hasBlendTrees = version >= kSceneMetadataVersionBlendTree;
        const bool hasIK = version >= kSceneMetadataVersion;
        const bool hasVideo = version >= kSceneMetadataVersionVideo;
        const bool hasLOD = version >= kSceneMetadataVersionLOD;
        const bool hasSpringBone = version >= kSceneMetadataVersionSpringBone;
        const bool hasTimeline = version >= kSceneMetadataVersionTimeline;
        const bool hasAnimationGraph = version >= kSceneMetadataVersionAnimationGraph;
        const bool hasMaterialPropertyBlocks = version >= kSceneMetadataVersionMaterialProperty;
        std::size_t headerSize = kSceneMetadataHeaderSizeV1;
        if (hasMaterialPropertyBlocks) {
            headerSize = kSceneMetadataHeaderSizeV9;
        } else if (hasAnimationGraph) {
            headerSize = kSceneMetadataHeaderSizeV8;
        } else if (hasTimeline) {
            headerSize = kSceneMetadataHeaderSizeV7;
        } else if (hasSpringBone) {
            headerSize = kSceneMetadataHeaderSizeV6;
        } else if (hasLOD) {
            headerSize = kSceneMetadataHeaderSizeLOD;
        } else if (hasVideo) {
            headerSize = kSceneMetadataHeaderSizeVideo;
        } else if (hasIK) {
            headerSize = kSceneMetadataHeaderSize;
        } else if (hasBlendTrees) {
            headerSize = kSceneMetadataHeaderSizeV2;
        }
        if (metadata.size() < headerSize) {
            return fail(error, "scene metadata header is truncated");
        }
        const std::uint32_t prefabSize = readU32(metadata, 8);
        const std::uint32_t vfxSize = readU32(metadata, 12);
        const std::uint32_t blendTreeSize = hasBlendTrees ? readU32(metadata, 16) : 0;
        const std::uint32_t ikSize = hasIK ? readU32(metadata, 20) : 0;
        const std::uint32_t lodSize = hasLOD ? readU32(metadata, 24) : 0;
        const std::uint32_t videoSize =
            hasSpringBone
                ? readU32(metadata, 28)
                : (hasLOD ? readU32(metadata, 28) : (hasVideo ? readU32(metadata, 24) : 0));
        const std::uint32_t springBoneSize = hasSpringBone ? readU32(metadata, 32) : 0;
        const std::uint32_t timelineSize =
            hasTimeline
                ? readU32(metadata, static_cast<std::uint32_t>(kSceneMetadataTimelineSizeOffset))
                : 0;
        const std::uint32_t animationGraphSize =
            hasAnimationGraph
                ? readU32(metadata,
                          static_cast<std::uint32_t>(kSceneMetadataAnimationGraphSizeOffset))
                : 0;
        const std::uint32_t animatorControllerSize =
            hasAnimationGraph
                ? readU32(metadata,
                          static_cast<std::uint32_t>(kSceneMetadataAnimatorControllerSizeOffset))
                : 0;
        const std::uint32_t materialPropertySize =
            hasMaterialPropertyBlocks
                ? readU32(metadata,
                          static_cast<std::uint32_t>(kSceneMetadataMaterialPropertySizeOffset))
                : 0;
        const std::uint32_t softBodySize =
            hasSpringBone
                ? readU32(metadata, static_cast<std::uint32_t>(kSceneMetadataSoftBodySizeOffset))
                : 0;
        const std::uint32_t destructibleSize =
            hasSpringBone
                ? readU32(metadata,
                          static_cast<std::uint32_t>(kSceneMetadataDestructibleSizeOffset))
                : 0;
        if (static_cast<std::uint64_t>(headerSize) + prefabSize + vfxSize + blendTreeSize + ikSize +
                lodSize + videoSize + springBoneSize + timelineSize + animationGraphSize +
                animatorControllerSize + materialPropertySize + softBodySize + destructibleSize !=
            metadata.size()) {
            return fail(error, "scene metadata size mismatch");
        }
        std::size_t offset = headerSize;
        const auto prefabBytes = metadata.subspan(offset, prefabSize);
        offset += prefabSize;
        const auto vfxBytes = metadata.subspan(offset, vfxSize);
        offset += vfxSize;
        const auto blendTreeBytes = metadata.subspan(offset, blendTreeSize);
        offset += blendTreeSize;
        const auto ikBytes = metadata.subspan(offset, ikSize);
        offset += ikSize;
        const auto lodBytes = metadata.subspan(offset, lodSize);
        offset += lodSize;
        const auto videoBytes = metadata.subspan(offset, videoSize);
        offset += videoSize;
        const auto springBoneBytes = metadata.subspan(offset, springBoneSize);
        offset += springBoneSize;
        const auto softBodyBytes = metadata.subspan(offset, softBodySize);
        offset += softBodySize;
        const auto destructibleBytes = metadata.subspan(offset, destructibleSize);
        offset += destructibleSize;
        const auto timelineBytes = metadata.subspan(offset, timelineSize);
        offset += timelineSize;
        const auto animationGraphBytes = metadata.subspan(offset, animationGraphSize);
        offset += animationGraphSize;
        const auto animatorControllerBytes = metadata.subspan(offset, animatorControllerSize);
        offset += animatorControllerSize;
        const auto materialPropertyBytes = metadata.subspan(offset, materialPropertySize);
        return decodePrefabSourceMetadata(prefabBytes, prefabs, error) &&
               decodeVfxEmitterMetadata(vfxBytes, emitters, error) &&
               decodeMaterialPropertyBlockMetadata(materialPropertyBytes, materialPropertyBlocks,
                                                   error) &&
               decodeAnimationBlendTreeMetadata(blendTreeBytes, blendTrees, error) &&
               decodeAnimationGraphMetadata(animationGraphBytes, animationGraphs, error) &&
               decodeAnimatorControllerMetadata(animatorControllerBytes, animatorControllers,
                                                error) &&
               decodeAnimationIKMetadata(ikBytes, iks, error) &&
               decodeAnimationLODMetadata(lodBytes, lods, error) &&
               decodeVideoPlayerMetadata(videoBytes, videoPlayers, error) &&
               decodeSpringBoneMetadata(springBoneBytes, springBones, error) &&
               decodeSoftBodyMetadata(softBodyBytes, softBodies, error) &&
               decodeDestructibleMetadata(destructibleBytes, destructibles, error) &&
               decodeTimelinePlayerConfigMetadata(timelineBytes, timelineConfigs, error);
    }
    return decodePrefabSourceMetadata(metadata, prefabs, error);
}

} // namespace detail
} // namespace hbn::scene
