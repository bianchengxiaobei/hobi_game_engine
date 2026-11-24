#include "scene_format.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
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

std::vector<std::byte> wrapScenePayload(std::span<const std::byte> payload) {
    if (payload.size() > std::numeric_limits<std::uint32_t>::max()) {
        return {};
    }
    std::vector<std::byte> result(kSceneEnvelopeHeaderSize + payload.size(), std::byte{0});
    std::copy(kEnvelopeMagic.begin(), kEnvelopeMagic.end(), result.begin());
    writeU16(result, 4, kSceneFormatVersion);
    writeU16(result, 6, static_cast<std::uint16_t>(kSceneEnvelopeHeaderSize));
    writeU32(result, 8, static_cast<std::uint32_t>(payload.size()));
    if (!payload.empty()) {
        std::copy(payload.begin(), payload.end(), result.begin() + kSceneEnvelopeHeaderSize);
    }
    return result;
}

bool unwrapScenePayload(std::span<const std::byte> bytes, std::vector<std::byte>& payload,
                        std::string* error) {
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
    if (headerSize != kSceneEnvelopeHeaderSize) {
        return fail(error, "unsupported scene envelope header size");
    }
    if (payloadSize != bytes.size() - kSceneEnvelopeHeaderSize) {
        return fail(error, "scene envelope payload size mismatch");
    }
    const std::span<const std::byte> body = bytes.subspan(kSceneEnvelopeHeaderSize);
    return migratePayload(version, body, payload, error);
}

} // namespace detail
} // namespace hbn::scene
