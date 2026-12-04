#include <hbn/streaming/world_manifest.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <limits>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::streaming {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

struct WorldMigrationStep {
    std::uint16_t from = 0;
    std::uint16_t to = 0;
    WorldMigrationFn apply = nullptr;
};

std::mutex gWorldMigrationMutex;
std::vector<WorldMigrationStep> gWorldMigrations;

bool migrateWorldPayload(std::uint32_t version, std::span<const std::byte> input,
                         std::vector<std::byte>& output, std::string* error) {
    if (version >= kWorldManifestSchema) {
        output.assign(input.begin(), input.end());
        return true;
    }

    std::vector<WorldMigrationStep> migrations;
    {
        std::lock_guard<std::mutex> lock(gWorldMigrationMutex);
        migrations = gWorldMigrations;
    }

    std::vector<std::byte> current(input.begin(), input.end());
    std::uint32_t guard = 0;
    while (version < kWorldManifestSchema) {
        if (++guard > 64) {
            return fail(error, "world manifest migration chain is too long");
        }
        const auto step = std::find_if(
            migrations.begin(), migrations.end(),
            [version](const WorldMigrationStep& candidate) { return candidate.from == version; });
        if (step == migrations.end()) {
            return fail(error,
                        "no world manifest migration from version " + std::to_string(version));
        }
        if (step->to <= version) {
            return fail(error, "world manifest migration does not advance the schema");
        }
        std::vector<std::byte> next;
        std::string migrationError;
        if (!step->apply(current, next, &migrationError)) {
            if (migrationError.empty()) {
                migrationError = "world manifest migration failed";
            }
            return fail(error, std::move(migrationError));
        }
        current = std::move(next);
        version = step->to;
    }
    output = std::move(current);
    return true;
}

#if defined(HBN_HAS_PARCEL)

using Json = parcel::assets::JsonValue;

const Json* member(const Json& object, std::string_view key) { return object.Find(key); }

std::string childPath(std::string_view path, std::string_view key) {
    std::string result(path);
    if (!result.empty()) {
        result.push_back('.');
    }
    result.append(key);
    return result;
}

bool readString(const Json& value, std::string& out, std::string_view path, std::string* error) {
    if (!value.IsString()) {
        return fail(error, std::string(path) + " must be a string");
    }
    out = value.string_value;
    return true;
}

bool readBool(const Json& value, bool& out, std::string_view path, std::string* error) {
    if (!value.IsBool()) {
        return fail(error, std::string(path) + " must be a boolean");
    }
    out = value.bool_value;
    return true;
}

bool readFloat(const Json& value, float& out, std::string_view path, std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value)) {
        return fail(error, std::string(path) + " must be a finite number");
    }
    out = static_cast<float>(value.number_value);
    return true;
}

bool readInt(const Json& value, int& out, std::string_view path, std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value)) {
        return fail(error, std::string(path) + " must be an integer");
    }
    if (value.number_value < static_cast<double>(std::numeric_limits<int>::min()) ||
        value.number_value > static_cast<double>(std::numeric_limits<int>::max()) ||
        std::floor(value.number_value) != value.number_value) {
        return fail(error, std::string(path) + " must be an integer in range");
    }
    out = static_cast<int>(value.number_value);
    return true;
}

bool readUInt(const Json& value, std::uint32_t& out, std::string_view path, std::string* error,
              std::uint32_t maxValue = std::numeric_limits<std::uint32_t>::max()) {
    if (!value.IsNumber() || !std::isfinite(value.number_value)) {
        return fail(error, std::string(path) + " must be an unsigned integer");
    }
    if (value.number_value < 0.0 || value.number_value > static_cast<double>(maxValue) ||
        std::floor(value.number_value) != value.number_value) {
        return fail(error, std::string(path) + " must be an unsigned integer in range");
    }
    out = static_cast<std::uint32_t>(value.number_value);
    return true;
}

bool readVec3(const Json& value, Vec3& out, std::string_view path, std::string* error) {
    if (!value.IsArray() || value.array_value.size() != 3) {
        return fail(error, std::string(path) + " must be an array of 3 numbers");
    }
    float values[3]{};
    for (std::size_t index = 0; index < 3; ++index) {
        if (!readFloat(value.array_value[index], values[index], path, error)) {
            return false;
        }
    }
    out = Vec3{values[0], values[1], values[2]};
    return true;
}

bool readStringArray(const Json& value, std::vector<std::string>& out, std::string_view path,
                     std::string* error) {
    if (!value.IsArray()) {
        return fail(error, std::string(path) + " must be an array of strings");
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        std::string entry;
        if (!readString(value.array_value[index], entry,
                        std::string(path) + "[" + std::to_string(index) + "]", error)) {
            return false;
        }
        out.push_back(std::move(entry));
    }
    return true;
}

bool readOptionalString(const Json& object, std::string_view key, std::string& out,
                        std::string_view path, std::string* error) {
    const Json* value = member(object, key);
    return value == nullptr || readString(*value, out, childPath(path, key), error);
}

bool readSettings(const Json& object, WorldSettingsRefs& out, std::string_view path,
                  std::string* error) {
    if (const Json* settings = member(object, "settings"); settings != nullptr) {
        if (!settings->IsObject()) {
            return fail(error, std::string(path) + ".settings must be an object");
        }
        if (!readOptionalString(*settings, "pipeline", out.pipeline, "settings", error) ||
            !readOptionalString(*settings, "frame", out.frame, "settings", error) ||
            !readOptionalString(*settings, "postProcess", out.postProcess, "settings", error) ||
            !readOptionalString(*settings, "shadow", out.shadow, "settings", error) ||
            !readOptionalString(*settings, "volumetricFog", out.volumetricFog, "settings", error) ||
            !readOptionalString(*settings, "water", out.water, "settings", error)) {
            return false;
        }
    }
    return true;
}

bool readStreaming(const Json& object, WorldStreamingSettings& out, std::string* error) {
    const Json* streaming = member(object, "streaming");
    if (streaming == nullptr) {
        return true;
    }
    if (!streaming->IsObject()) {
        return fail(error, "streaming must be an object");
    }
    if (const Json* value = member(*streaming, "loadRadius");
        value != nullptr && !readInt(*value, out.loadRadius, "streaming.loadRadius", error)) {
        return false;
    }
    if (const Json* value = member(*streaming, "unloadRadius");
        value != nullptr && !readInt(*value, out.unloadRadius, "streaming.unloadRadius", error)) {
        return false;
    }
    if (const Json* value = member(*streaming, "hlodRadius");
        value != nullptr && !readInt(*value, out.hlodRadius, "streaming.hlodRadius", error)) {
        return false;
    }
    if (const Json* value = member(*streaming, "maxActiveCells");
        value != nullptr &&
        !readUInt(*value, out.maxActiveCells, "streaming.maxActiveCells", error)) {
        return false;
    }
    if (const Json* value = member(*streaming, "maxRequestsPerFrame");
        value != nullptr &&
        !readUInt(*value, out.maxRequestsPerFrame, "streaming.maxRequestsPerFrame", error)) {
        return false;
    }
    if (const Json* value = member(*streaming, "maxInstancesPerFrame");
        value != nullptr &&
        !readUInt(*value, out.maxInstancesPerFrame, "streaming.maxInstancesPerFrame", error)) {
        return false;
    }
    if (const Json* value = member(*streaming, "maxUnloadEntitiesPerUpdate");
        value != nullptr && !readUInt(*value, out.maxUnloadEntitiesPerUpdate,
                                      "streaming.maxUnloadEntitiesPerUpdate", error)) {
        return false;
    }
    if (const Json* value = member(*streaming, "budgetMs");
        value != nullptr && !readFloat(*value, out.budgetMs, "streaming.budgetMs", error)) {
        return false;
    }
    if (out.loadRadius < 0 || out.unloadRadius < out.loadRadius || out.hlodRadius < 0) {
        return fail(error, "streaming radii must satisfy 0 <= load <= unload");
    }
    if (out.maxActiveCells == 0 || out.maxRequestsPerFrame == 0 || out.maxInstancesPerFrame == 0) {
        return fail(error, "streaming limits must be positive");
    }
    if (!(out.budgetMs > 0.0f) || !std::isfinite(out.budgetMs)) {
        return fail(error, "streaming.budgetMs must be finite and positive");
    }
    return true;
}

bool readCell(const Json& object, std::size_t index, std::uint32_t cellCount, WorldCellDesc& out,
              std::string* error) {
    const std::string path = "cells[" + std::to_string(index) + "]";
    if (!object.IsObject()) {
        return fail(error, path + " must be an object");
    }

    const Json* slot = member(object, "slot");
    if (slot == nullptr) {
        return fail(error, path + ".slot is required");
    }
    std::uint32_t rawSlot = 0;
    if (!readUInt(*slot, rawSlot, path + ".slot", error, 65535) || rawSlot == 0) {
        return fail(error, path + ".slot must be between 1 and 65535");
    }
    if (rawSlot > cellCount) {
        return fail(error, path + ".slot exceeds the grid cell count");
    }
    out.slot = static_cast<std::uint16_t>(rawSlot);
    if (!readOptionalString(object, "id", out.id, path, error) ||
        !readOptionalString(object, "scene", out.scene, path, error) ||
        !readOptionalString(object, "sceneMetadata", out.sceneMetadata, path, error) ||
        !readOptionalString(object, "terrain", out.terrain, path, error) ||
        !readOptionalString(object, "hlod", out.hlod, path, error)) {
        return false;
    }

    if (const Json* vegetation = member(object, "vegetation");
        vegetation != nullptr &&
        !readStringArray(*vegetation, out.vegetation, path + ".vegetation", error)) {
        return false;
    }
    if (const Json* water = member(object, "water");
        water != nullptr && !readStringArray(*water, out.water, path + ".water", error)) {
        return false;
    }
    if (const Json* alwaysLoaded = member(object, "alwaysLoaded");
        alwaysLoaded != nullptr &&
        !readBool(*alwaysLoaded, out.alwaysLoaded, path + ".alwaysLoaded", error)) {
        return false;
    }

    if (const Json* bounds = member(object, "bounds"); bounds != nullptr) {
        if (!bounds->IsArray() || bounds->array_value.size() != 6) {
            return fail(error, path + ".bounds must be an array of 6 numbers");
        }
        float values[6]{};
        for (std::size_t axis = 0; axis < 6; ++axis) {
            if (!readFloat(bounds->array_value[axis], values[axis], path + ".bounds", error)) {
                return false;
            }
        }
        if (values[3] < 0.0f || values[4] < 0.0f || values[5] < 0.0f) {
            return fail(error, path + ".bounds size must not be negative");
        }
        out.boundsMin = Vec3{values[0], values[1], values[2]};
        out.boundsSize = Vec3{values[3], values[4], values[5]};
    }
    return true;
}

bool parseRoot(const Json& root, WorldManifest& out, std::string* error) {
    if (!root.IsObject()) {
        return fail(error, "world manifest root must be an object");
    }
    const Json* schema = member(root, "schema");
    if (schema == nullptr) {
        return fail(error, "schema is required");
    }
    std::uint32_t schemaValue = 0;
    if (!readUInt(*schema, schemaValue, "schema", error) || schemaValue != kWorldManifestSchema) {
        return fail(error, "unsupported world manifest schema");
    }
    out.schema = schemaValue;

    if (!readOptionalString(root, "name", out.name, "", error)) {
        return false;
    }
    if (const Json* origin = member(root, "origin");
        origin != nullptr && !readVec3(*origin, out.origin, "origin", error)) {
        return false;
    }
    if (const Json* cellSize = member(root, "cellSize");
        cellSize != nullptr && !readFloat(*cellSize, out.cellSize, "cellSize", error)) {
        return false;
    }
    if (!(out.cellSize > 0.0f) || !std::isfinite(out.cellSize)) {
        return fail(error, "cellSize must be finite and positive");
    }
    if (const Json* terrainChunkSize = member(root, "terrainChunkSize");
        terrainChunkSize != nullptr &&
        !readFloat(*terrainChunkSize, out.terrainChunkSize, "terrainChunkSize", error)) {
        return false;
    }
    if (!(out.terrainChunkSize > 0.0f) || !std::isfinite(out.terrainChunkSize)) {
        return fail(error, "terrainChunkSize must be finite and positive");
    }

    if (const Json* grid = member(root, "grid"); grid != nullptr) {
        if (!grid->IsArray() || grid->array_value.size() != 2) {
            return fail(error, "grid must be an array of 2 unsigned integers");
        }
        if (!readUInt(grid->array_value[0], out.gridX, "grid[0]", error, 65535) ||
            !readUInt(grid->array_value[1], out.gridZ, "grid[1]", error, 65535)) {
            return false;
        }
    }
    const std::uint64_t cellCount = static_cast<std::uint64_t>(out.gridX) * out.gridZ;
    if (out.gridX == 0 || out.gridZ == 0 || cellCount > 65535) {
        return fail(error, "grid must contain between 1 and 65535 cells");
    }

    if (!readSettings(root, out.settings, "", error) ||
        !readStreaming(root, out.streaming, error)) {
        return false;
    }

    const Json* cells = member(root, "cells");
    if (cells == nullptr) {
        return fail(error, "cells is required");
    }
    if (!cells->IsArray()) {
        return fail(error, "cells must be an array");
    }
    out.cells.clear();
    out.cells.reserve(cells->array_value.size());
    std::unordered_set<std::uint16_t> slots;
    slots.reserve(cells->array_value.size());
    for (std::size_t index = 0; index < cells->array_value.size(); ++index) {
        WorldCellDesc cell;
        if (!readCell(cells->array_value[index], index, static_cast<std::uint32_t>(cellCount), cell,
                      error)) {
            return false;
        }
        if (!slots.insert(cell.slot).second) {
            return fail(error, "cells[" + std::to_string(index) + "].slot is duplicated");
        }
        out.cells.push_back(std::move(cell));
    }
    return true;
}

#endif

constexpr std::uint32_t kMaxWorldManifestCells = 65535;
constexpr std::size_t kMaxWorldManifestString = 1u << 20;

template <typename T> void appendBinary(std::vector<std::byte>& out, const T& value) {
    std::array<std::byte, sizeof(T)> bytes{};
    std::memcpy(bytes.data(), &value, sizeof(T));
    out.insert(out.end(), bytes.begin(), bytes.end());
}

bool appendBinaryString(std::vector<std::byte>& out, std::string_view value) {
    if (value.size() > kMaxWorldManifestString ||
        value.size() > std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    appendBinary(out, static_cast<std::uint32_t>(value.size()));
    out.insert(out.end(), reinterpret_cast<const std::byte*>(value.data()),
               reinterpret_cast<const std::byte*>(value.data()) + value.size());
    return true;
}

void appendBinaryVec3(std::vector<std::byte>& out, Vec3 value) {
    appendBinary(out, value.x);
    appendBinary(out, value.y);
    appendBinary(out, value.z);
}

struct BinaryReader {
    std::span<const std::byte> data;
    std::size_t offset = 0;

    bool atEnd() const noexcept { return offset == data.size(); }

    template <typename T> bool read(T& out) {
        if (data.size() - offset < sizeof(T)) {
            return false;
        }
        std::memcpy(&out, data.data() + offset, sizeof(T));
        offset += sizeof(T);
        return true;
    }

    bool readString(std::string& out) {
        std::uint32_t size = 0;
        if (!read(size) || size > kMaxWorldManifestString || size > data.size() - offset) {
            return false;
        }
        out.assign(reinterpret_cast<const char*>(data.data() + offset), size);
        offset += size;
        return true;
    }

    bool readVec3(Vec3& out) { return read(out.x) && read(out.y) && read(out.z); }
};

bool validateBinaryManifest(const WorldManifest& manifest, std::string* error) {
    if (manifest.schema != kWorldManifestSchema) {
        return fail(error, "unsupported world manifest schema");
    }
    if (!std::isfinite(manifest.origin.x) || !std::isfinite(manifest.origin.y) ||
        !std::isfinite(manifest.origin.z)) {
        return fail(error, "world manifest origin is invalid");
    }
    if (!(manifest.cellSize > 0.0f) || !std::isfinite(manifest.cellSize)) {
        return fail(error, "cellSize must be finite and positive");
    }
    if (!(manifest.terrainChunkSize > 0.0f) || !std::isfinite(manifest.terrainChunkSize)) {
        return fail(error, "terrainChunkSize must be finite and positive");
    }
    const std::uint64_t cellCount = static_cast<std::uint64_t>(manifest.gridX) * manifest.gridZ;
    if (manifest.gridX == 0 || manifest.gridZ == 0 || cellCount > 65535) {
        return fail(error, "grid must contain between 1 and 65535 cells");
    }
    if (manifest.streaming.loadRadius < 0 || manifest.streaming.unloadRadius < 0 ||
        manifest.streaming.hlodRadius < 0 ||
        manifest.streaming.unloadRadius < manifest.streaming.loadRadius) {
        return fail(error, "streaming radii must satisfy 0 <= load <= unload");
    }
    if (manifest.streaming.maxActiveCells == 0 || manifest.streaming.maxRequestsPerFrame == 0 ||
        manifest.streaming.maxInstancesPerFrame == 0) {
        return fail(error, "streaming limits must be positive");
    }
    if (!(manifest.streaming.budgetMs > 0.0f) || !std::isfinite(manifest.streaming.budgetMs)) {
        return fail(error, "streaming.budgetMs must be finite and positive");
    }

    std::unordered_set<std::uint16_t> slots;
    slots.reserve(manifest.cells.size());
    for (std::size_t index = 0; index < manifest.cells.size(); ++index) {
        const WorldCellDesc& cell = manifest.cells[index];
        if (cell.slot == 0 || cell.slot > cellCount) {
            return fail(error, "world manifest cell slot is out of range");
        }
        if (!slots.insert(cell.slot).second) {
            return fail(error, "world manifest cell slot is duplicated");
        }
        if (!std::isfinite(cell.boundsMin.x) || !std::isfinite(cell.boundsMin.y) ||
            !std::isfinite(cell.boundsMin.z) || !std::isfinite(cell.boundsSize.x) ||
            !std::isfinite(cell.boundsSize.y) || !std::isfinite(cell.boundsSize.z) ||
            cell.boundsSize.x < 0.0f || cell.boundsSize.y < 0.0f || cell.boundsSize.z < 0.0f) {
            return fail(error, "world manifest cell bounds are invalid");
        }
    }
    return true;
}

} // namespace

bool registerWorldMigration(std::uint16_t fromVersion, std::uint16_t toVersion,
                            WorldMigrationFn apply) {
    if (apply == nullptr || fromVersion >= toVersion) {
        return false;
    }
    std::lock_guard<std::mutex> lock(gWorldMigrationMutex);
    const auto existing = std::find_if(
        gWorldMigrations.begin(), gWorldMigrations.end(),
        [fromVersion](const WorldMigrationStep& step) { return step.from == fromVersion; });
    if (existing != gWorldMigrations.end()) {
        return false;
    }
    gWorldMigrations.push_back(WorldMigrationStep{fromVersion, toVersion, apply});
    return true;
}

bool parseWorldManifest(std::string_view text, WorldManifest& out, std::string* error) {
#if defined(HBN_HAS_PARCEL)
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return fail(error, parsed.GetError().ToString());
    }
    const Json* schema = member(parsed.Value(), "schema");
    if (schema == nullptr) {
        return fail(error, "schema is required");
    }
    std::uint32_t schemaValue = 0;
    if (!readUInt(*schema, schemaValue, "schema", error)) {
        return false;
    }
    if (schemaValue > kWorldManifestSchema) {
        return fail(error, "unsupported world manifest schema " + std::to_string(schemaValue));
    }
    if (schemaValue < kWorldManifestSchema) {
        std::vector<std::byte> migrated;
        const auto* data = reinterpret_cast<const std::byte*>(text.data());
        if (!migrateWorldPayload(schemaValue, std::span<const std::byte>(data, text.size()),
                                 migrated, error)) {
            return false;
        }
        const std::string_view migratedText(reinterpret_cast<const char*>(migrated.data()),
                                            migrated.size());
        auto migratedJson = parcel::assets::ParseJson(migratedText);
        if (!migratedJson) {
            return fail(error, migratedJson.GetError().ToString());
        }
        WorldManifest result;
        if (!parseRoot(migratedJson.Value(), result, error)) {
            return false;
        }
        out = std::move(result);
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    WorldManifest result;
    if (!parseRoot(parsed.Value(), result, error)) {
        return false;
    }
    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
#else
    (void)text;
    (void)out;
    return fail(error, "world manifest parsing requires Parcel");
#endif
}

bool parseWorldManifest(std::span<const std::byte> bytes, WorldManifest& out, std::string* error) {
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return parseWorldManifest(text, out, error);
}

std::string serializeWorldManifest(const WorldManifest& manifest) {
    const auto quote = [](std::string_view value) {
        std::string result;
        result.reserve(value.size() + 2);
        result.push_back('"');
        for (const char character : value) {
            switch (character) {
            case '"':
                result += "\\\"";
                break;
            case '\\':
                result += "\\\\";
                break;
            case '\n':
                result += "\\n";
                break;
            case '\r':
                result += "\\r";
                break;
            case '\t':
                result += "\\t";
                break;
            default:
                result.push_back(character);
                break;
            }
        }
        result.push_back('"');
        return result;
    };
    const auto strings = [&quote](const std::vector<std::string>& values) {
        std::string result = "[";
        for (std::size_t index = 0; index < values.size(); ++index) {
            if (index != 0) {
                result += ", ";
            }
            result += quote(values[index]);
        }
        result.push_back(']');
        return result;
    };

    std::ostringstream out;
    out << std::setprecision(9);
    out << "{\n";
    out << "  \"schema\": " << manifest.schema << ",\n";
    out << "  \"name\": " << quote(manifest.name) << ",\n";
    out << "  \"origin\": [" << manifest.origin.x << ", " << manifest.origin.y << ", "
        << manifest.origin.z << "],\n";
    out << "  \"cellSize\": " << manifest.cellSize << ",\n";
    out << "  \"grid\": [" << manifest.gridX << ", " << manifest.gridZ << "],\n";
    out << "  \"terrainChunkSize\": " << manifest.terrainChunkSize << ",\n";

    const WorldSettingsRefs& settings = manifest.settings;
    if (!settings.pipeline.empty() || !settings.frame.empty() || !settings.postProcess.empty() ||
        !settings.shadow.empty() || !settings.volumetricFog.empty() || !settings.water.empty()) {
        out << "  \"settings\": {\n";
        bool first = true;
        const auto setting = [&](std::string_view key, const std::string& value) {
            if (value.empty()) {
                return;
            }
            if (!first) {
                out << ",\n";
            }
            first = false;
            out << "    " << quote(key) << ": " << quote(value);
        };
        setting("pipeline", settings.pipeline);
        setting("frame", settings.frame);
        setting("postProcess", settings.postProcess);
        setting("shadow", settings.shadow);
        setting("volumetricFog", settings.volumetricFog);
        setting("water", settings.water);
        out << "\n  },\n";
    } else {
        out << "  \"settings\": {},\n";
    }

    out << "  \"streaming\": {\n";
    out << "    \"loadRadius\": " << manifest.streaming.loadRadius << ",\n";
    out << "    \"unloadRadius\": " << manifest.streaming.unloadRadius << ",\n";
    out << "    \"hlodRadius\": " << manifest.streaming.hlodRadius << ",\n";
    out << "    \"maxActiveCells\": " << manifest.streaming.maxActiveCells << ",\n";
    out << "    \"maxRequestsPerFrame\": " << manifest.streaming.maxRequestsPerFrame << ",\n";
    out << "    \"maxInstancesPerFrame\": " << manifest.streaming.maxInstancesPerFrame << ",\n";
    out << "    \"maxUnloadEntitiesPerUpdate\": " << manifest.streaming.maxUnloadEntitiesPerUpdate
        << ",\n";
    out << "    \"budgetMs\": " << manifest.streaming.budgetMs << "\n";
    out << "  },\n";
    out << "  \"cells\": [\n";
    for (std::size_t index = 0; index < manifest.cells.size(); ++index) {
        const WorldCellDesc& cell = manifest.cells[index];
        out << "    {\"id\": " << quote(cell.id) << ", \"slot\": " << cell.slot << ", \"bounds\": ["
            << cell.boundsMin.x << ", " << cell.boundsMin.y << ", " << cell.boundsMin.z << ", "
            << cell.boundsSize.x << ", " << cell.boundsSize.y << ", " << cell.boundsSize.z << "]";
        if (!cell.scene.empty()) {
            out << ", \"scene\": " << quote(cell.scene);
        }
        if (!cell.sceneMetadata.empty()) {
            out << ", \"sceneMetadata\": " << quote(cell.sceneMetadata);
        }
        if (!cell.terrain.empty()) {
            out << ", \"terrain\": " << quote(cell.terrain);
        }
        if (!cell.vegetation.empty()) {
            out << ", \"vegetation\": " << strings(cell.vegetation);
        }
        if (!cell.water.empty()) {
            out << ", \"water\": " << strings(cell.water);
        }
        if (!cell.hlod.empty()) {
            out << ", \"hlod\": " << quote(cell.hlod);
        }
        out << ", \"alwaysLoaded\": " << (cell.alwaysLoaded ? "true" : "false") << '}';
        if (index + 1 < manifest.cells.size()) {
            out << ',';
        }
        out << '\n';
    }
    out << "  ]\n";
    out << "}\n";
    return out.str();
}

std::vector<std::byte> serializeWorldManifestBinary(const WorldManifest& manifest) {
    if (manifest.cells.size() > kMaxWorldManifestCells) {
        return {};
    }

    std::vector<std::byte> out;
    out.reserve(256 + manifest.cells.size() * 96);
    out.insert(out.end(), reinterpret_cast<const std::byte*>(kWorldManifestBinaryMagic),
               reinterpret_cast<const std::byte*>(kWorldManifestBinaryMagic) +
                   sizeof(kWorldManifestBinaryMagic));
    appendBinary(out, kWorldManifestBinaryVersion);
    appendBinary(out, static_cast<std::uint16_t>(0));
    appendBinary(out, manifest.schema);
    if (!appendBinaryString(out, manifest.name)) {
        return {};
    }
    appendBinaryVec3(out, manifest.origin);
    appendBinary(out, manifest.cellSize);
    appendBinary(out, manifest.gridX);
    appendBinary(out, manifest.gridZ);
    appendBinary(out, manifest.terrainChunkSize);
    if (!appendBinaryString(out, manifest.settings.pipeline) ||
        !appendBinaryString(out, manifest.settings.frame) ||
        !appendBinaryString(out, manifest.settings.postProcess) ||
        !appendBinaryString(out, manifest.settings.shadow) ||
        !appendBinaryString(out, manifest.settings.volumetricFog) ||
        !appendBinaryString(out, manifest.settings.water)) {
        return {};
    }
    appendBinary(out, static_cast<std::int32_t>(manifest.streaming.loadRadius));
    appendBinary(out, static_cast<std::int32_t>(manifest.streaming.unloadRadius));
    appendBinary(out, static_cast<std::int32_t>(manifest.streaming.hlodRadius));
    appendBinary(out, manifest.streaming.maxActiveCells);
    appendBinary(out, manifest.streaming.maxRequestsPerFrame);
    appendBinary(out, manifest.streaming.maxInstancesPerFrame);
    appendBinary(out, manifest.streaming.maxUnloadEntitiesPerUpdate);
    appendBinary(out, manifest.streaming.budgetMs);

    appendBinary(out, static_cast<std::uint32_t>(manifest.cells.size()));
    for (const WorldCellDesc& cell : manifest.cells) {
        if (!appendBinaryString(out, cell.id)) {
            return {};
        }
        appendBinary(out, cell.slot);
        appendBinary(out, static_cast<std::uint16_t>(0));
        appendBinaryVec3(out, cell.boundsMin);
        appendBinaryVec3(out, cell.boundsSize);
        if (!appendBinaryString(out, cell.scene) || !appendBinaryString(out, cell.sceneMetadata) ||
            !appendBinaryString(out, cell.terrain) || !appendBinaryString(out, cell.hlod)) {
            return {};
        }
        appendBinary(out, static_cast<std::uint32_t>(cell.vegetation.size()));
        for (const std::string& entry : cell.vegetation) {
            if (!appendBinaryString(out, entry)) {
                return {};
            }
        }
        appendBinary(out, static_cast<std::uint32_t>(cell.water.size()));
        for (const std::string& entry : cell.water) {
            if (!appendBinaryString(out, entry)) {
                return {};
            }
        }
        appendBinary(out, static_cast<std::uint8_t>(cell.alwaysLoaded ? 1 : 0));
    }
    return out;
}

bool parseWorldManifestBinary(std::span<const std::byte> bytes, WorldManifest& out,
                              std::string* error) {
    if (bytes.size() < sizeof(kWorldManifestBinaryMagic) ||
        std::memcmp(bytes.data(), kWorldManifestBinaryMagic, sizeof(kWorldManifestBinaryMagic)) !=
            0) {
        return fail(error, "invalid binary world manifest magic");
    }

    BinaryReader reader{bytes, sizeof(kWorldManifestBinaryMagic)};
    std::uint16_t version = 0;
    std::uint16_t reserved = 0;
    if (!reader.read(version) || !reader.read(reserved)) {
        return fail(error, "binary world manifest header is truncated");
    }
    if ((version < 2 || version > kWorldManifestBinaryVersion) || reserved != 0) {
        return fail(error, "unsupported binary world manifest version");
    }

    WorldManifest result;
    std::uint32_t cellCountValue = 0;
    if (!reader.read(result.schema) || !reader.readString(result.name) ||
        !reader.readVec3(result.origin) || !reader.read(result.cellSize) ||
        !reader.read(result.gridX) || !reader.read(result.gridZ) ||
        !reader.read(result.terrainChunkSize) || !reader.readString(result.settings.pipeline) ||
        !reader.readString(result.settings.frame) ||
        !reader.readString(result.settings.postProcess) ||
        !reader.readString(result.settings.shadow) ||
        !reader.readString(result.settings.volumetricFog)) {
        return fail(error, "binary world manifest settings are truncated");
    }
    if (version >= 3 && !reader.readString(result.settings.water)) {
        return fail(error, "binary world manifest settings are truncated");
    }

    std::int32_t loadRadius = 0;
    std::int32_t unloadRadius = 0;
    std::int32_t hlodRadius = 0;
    if (!reader.read(loadRadius) || !reader.read(unloadRadius) || !reader.read(hlodRadius) ||
        !reader.read(result.streaming.maxActiveCells) ||
        !reader.read(result.streaming.maxRequestsPerFrame) ||
        !reader.read(result.streaming.maxInstancesPerFrame) ||
        !reader.read(result.streaming.maxUnloadEntitiesPerUpdate) ||
        !reader.read(result.streaming.budgetMs) || !reader.read(cellCountValue)) {
        return fail(error, "binary world manifest streaming data is truncated");
    }
    result.streaming.loadRadius = loadRadius;
    result.streaming.unloadRadius = unloadRadius;
    result.streaming.hlodRadius = hlodRadius;
    if (cellCountValue > kMaxWorldManifestCells) {
        return fail(error, "binary world manifest has too many cells");
    }

    result.cells.reserve(cellCountValue);
    for (std::uint32_t index = 0; index < cellCountValue; ++index) {
        WorldCellDesc cell;
        std::uint16_t reservedCell = 0;
        std::uint32_t vegetationCount = 0;
        std::uint32_t waterCount = 0;
        std::uint8_t alwaysLoaded = 0;
        if (!reader.readString(cell.id) || !reader.read(cell.slot) || !reader.read(reservedCell) ||
            reservedCell != 0 || !reader.readVec3(cell.boundsMin) ||
            !reader.readVec3(cell.boundsSize) || !reader.readString(cell.scene) ||
            !reader.readString(cell.sceneMetadata) || !reader.readString(cell.terrain) ||
            !reader.readString(cell.hlod) || !reader.read(vegetationCount) ||
            vegetationCount > kMaxWorldManifestCells) {
            return fail(error, "binary world manifest cell is truncated");
        }
        cell.vegetation.reserve(vegetationCount);
        for (std::uint32_t item = 0; item < vegetationCount; ++item) {
            std::string entry;
            if (!reader.readString(entry)) {
                return fail(error, "binary world manifest vegetation is truncated");
            }
            cell.vegetation.push_back(std::move(entry));
        }
        if (!reader.read(waterCount) || waterCount > kMaxWorldManifestCells) {
            return fail(error, "binary world manifest water is truncated");
        }
        cell.water.reserve(waterCount);
        for (std::uint32_t item = 0; item < waterCount; ++item) {
            std::string entry;
            if (!reader.readString(entry)) {
                return fail(error, "binary world manifest water is truncated");
            }
            cell.water.push_back(std::move(entry));
        }
        if (!reader.read(alwaysLoaded) || alwaysLoaded > 1) {
            return fail(error, "binary world manifest cell flags are invalid");
        }
        cell.alwaysLoaded = alwaysLoaded != 0;
        result.cells.push_back(std::move(cell));
    }

    if (!reader.atEnd()) {
        return fail(error, "binary world manifest has trailing data");
    }
    if (!validateBinaryManifest(result, error)) {
        return false;
    }
    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool parseWorldManifestAny(std::span<const std::byte> bytes, WorldManifest& out,
                           std::string* error) {
    if (bytes.size() >= sizeof(kWorldManifestBinaryMagic) &&
        std::memcmp(bytes.data(), kWorldManifestBinaryMagic, sizeof(kWorldManifestBinaryMagic)) ==
            0) {
        return parseWorldManifestBinary(bytes, out, error);
    }
    return parseWorldManifest(bytes, out, error);
}

bool buildWorldPartition(const WorldManifest& manifest, WorldPartition& out, std::string* error) {
    const std::uint64_t cellCount = static_cast<std::uint64_t>(manifest.gridX) * manifest.gridZ;
    if (manifest.gridX == 0 || manifest.gridZ == 0 || cellCount > 65535) {
        return fail(error, "world manifest grid is invalid");
    }
    if (!(manifest.cellSize > 0.0f) || !std::isfinite(manifest.cellSize)) {
        return fail(error, "world manifest cellSize is invalid");
    }

    WorldPartitionConfig config;
    config.origin = manifest.origin;
    config.cellSize = manifest.cellSize;
    config.cellCountX = manifest.gridX;
    config.cellCountZ = manifest.gridZ;
    if (!out.configure(config, error)) {
        return false;
    }

    for (const WorldCellDesc& source : manifest.cells) {
        if (source.slot == 0 || source.slot > cellCount) {
            return fail(error, "world manifest cell slot is out of range");
        }
        const std::uint32_t index = static_cast<std::uint32_t>(source.slot - 1);
        CellDesc cell;
        cell.coord = CellCoord{static_cast<std::int32_t>(index % manifest.gridX),
                               static_cast<std::int32_t>(index / manifest.gridX)};
        cell.slot = source.slot;
        cell.id = source.id;
        cell.scene = source.scene;
        cell.sceneMetadata = source.sceneMetadata;
        cell.terrain = source.terrain;
        cell.vegetation = source.vegetation;
        cell.water = source.water;
        cell.hlod = source.hlod;
        cell.alwaysLoaded = source.alwaysLoaded;
        if (!out.addCell(std::move(cell), error)) {
            return false;
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::streaming
