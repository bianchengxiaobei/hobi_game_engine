#include "AnimCompress.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <vector>

#include <hbn/animation/abh_format.hpp>

#include "anim/clip/Clip.h"
#include "anim/clip/ClipIO.h"

namespace hbn::anim_compress {
namespace {

constexpr std::uint64_t kMaxPayloadBytes = 1ull << 31;
constexpr float kVerifySlack = 1.0e-6f;

using Header = hbn::animation::abh::Header;

struct CurveStats {
    std::size_t originalKeys = 0;
    std::size_t reducedKeys = 0;
};

bool fail(std::string& error, const std::string& message) {
    error = message;
    return false;
}

bool createParentDirectories(const std::string& path, std::string& error) {
    const std::filesystem::path parent = std::filesystem::path(path).parent_path();
    if (parent.empty())
        return true;
    std::error_code code;
    std::filesystem::create_directories(parent, code);
    if (code) {
        error = "cannot create directory " + parent.string() + ": " + code.message();
        return false;
    }
    return true;
}

bool readBytes(const std::string& path, std::vector<std::uint8_t>& bytes, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return fail(error, "cannot open " + path);
    bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (bytes.empty())
        return fail(error, "empty file: " + path);
    return true;
}

std::span<const std::byte> byteView(const std::vector<std::uint8_t>& bytes) {
    return std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()),
                                      bytes.size());
}

std::uint64_t hashBytes(const std::vector<std::uint8_t>& bytes) {
    return hbn::animation::abh::hashBytes(byteView(bytes));
}

void writeHeader(std::ostream& stream, const Header& header) {
    const auto bytes = hbn::animation::abh::encodeHeader(header);
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
}

bool readHeader(std::istream& stream, Header& header, std::string& error) {
    std::array<std::byte, hbn::animation::abh::kHeaderSize> bytes{};
    stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (stream.gcount() != static_cast<std::streamsize>(bytes.size())) {
        return fail(error, "animation compression header is truncated");
    }
    return hbn::animation::abh::decodeHeader(bytes, header, error);
}
float curveErrorAt(const anim::Curve& original, const anim::Curve& reduced, float time) {
    return std::abs(original.evaluate(time) - reduced.evaluate(time));
}

float curveMaxError(const anim::Curve& original, const anim::Curve& reduced) {
    if (original.keys.empty())
        return 0.0f;
    float maximum = 0.0f;
    const auto sample = [&](float time) {
        maximum = std::max(maximum, curveErrorAt(original, reduced, time));
    };
    for (std::size_t index = 0; index < original.keys.size(); ++index) {
        sample(original.keys[index].time);
        if (index + 1 < original.keys.size()) {
            const float left = original.keys[index].time;
            const float right = original.keys[index + 1].time;
            sample(left + (right - left) * 0.25f);
            sample(left + (right - left) * 0.5f);
            sample(left + (right - left) * 0.75f);
        }
    }
    for (const anim::Keyframe& key : reduced.keys)
        sample(key.time);
    return maximum;
}

bool removable(const anim::Curve& original, const anim::Curve& candidate, std::size_t removedIndex,
               float removedTime, float epsilon) {
    const float left = candidate.keys[removedIndex - 1].time;
    const float removed = removedTime;
    const float right = candidate.keys[removedIndex].time;
    const float samples[] = {
        removed,
        left + (removed - left) * 0.25f,
        left + (removed - left) * 0.5f,
        left + (removed - left) * 0.75f,
        removed + (right - removed) * 0.25f,
        removed + (right - removed) * 0.5f,
        removed + (right - removed) * 0.75f,
    };
    for (const float time : samples) {
        if (curveErrorAt(original, candidate, time) > epsilon)
            return false;
    }
    return true;
}

anim::Curve reduceCurve(const anim::Curve& curve, float epsilon, CurveStats& stats) {
    stats.originalKeys += curve.keys.size();
    if (curve.keys.size() <= 2) {
        stats.reducedKeys += curve.keys.size();
        return curve;
    }
    anim::Curve result = curve;
    for (std::size_t index = 1; index + 1 < result.keys.size();) {
        const float removedTime = result.keys[index].time;
        anim::Curve candidate = result;
        candidate.keys.erase(candidate.keys.begin() + static_cast<std::ptrdiff_t>(index));
        if (removable(curve, candidate, index, removedTime, epsilon)) {
            result = std::move(candidate);
        } else {
            ++index;
        }
    }
    stats.reducedKeys += result.keys.size();
    return result;
}

float clipMaxError(const anim::BoneLocalClip& original, const anim::BoneLocalClip& reduced) {
    float maximum = 0.0f;
    for (std::size_t channel = 0; channel < original.channels.size(); ++channel) {
        const anim::BoneChannel& source = original.channels[channel];
        const anim::BoneChannel& target = reduced.channels[channel];
        for (int axis = 0; axis < 3; ++axis) {
            maximum =
                std::max(maximum, curveMaxError(source.position[axis], target.position[axis]));
            maximum = std::max(maximum, curveMaxError(source.scale[axis], target.scale[axis]));
        }
        for (int axis = 0; axis < 4; ++axis) {
            maximum =
                std::max(maximum, curveMaxError(source.rotation[axis], target.rotation[axis]));
        }
    }
    for (std::size_t property = 0; property < original.properties.size(); ++property) {
        maximum = std::max(maximum, curveMaxError(original.properties[property].curve,
                                                  reduced.properties[property].curve));
    }
    return maximum;
}

std::unique_ptr<anim::BoneLocalClip> reduceClip(const anim::BoneLocalClip& input, float epsilon,
                                                std::size_t& originalKeys,
                                                std::size_t& reducedKeys) {
    std::unique_ptr<anim::BoneLocalClip> result = std::make_unique<anim::BoneLocalClip>();
    result->length = input.length;
    result->looping = input.looping;
    result->averageSpeed = input.averageSpeed;
    result->markers = input.markers;
    result->properties = input.properties;
    result->channels = input.channels;

    CurveStats stats;
    for (anim::BoneChannel& channel : result->channels) {
        for (int axis = 0; axis < 3; ++axis) {
            channel.position[axis] = reduceCurve(channel.position[axis], epsilon, stats);
            channel.scale[axis] = reduceCurve(channel.scale[axis], epsilon, stats);
        }
        for (int axis = 0; axis < 4; ++axis) {
            channel.rotation[axis] = reduceCurve(channel.rotation[axis], epsilon, stats);
        }
    }
    for (anim::PropertyChannel& property : result->properties) {
        property.curve = reduceCurve(property.curve, epsilon, stats);
    }
    originalKeys = stats.originalKeys;
    reducedKeys = stats.reducedKeys;
    return result;
}

bool writePayload(const std::string& output, const Header& header,
                  const std::vector<std::uint8_t>& payload, std::string& error) {
    if (!createParentDirectories(output, error))
        return false;
    std::ofstream file(output, std::ios::binary);
    if (!file)
        return fail(error, "cannot open " + output);
    writeHeader(file, header);
    file.write(reinterpret_cast<const char*>(payload.data()),
               static_cast<std::streamsize>(payload.size()));
    if (!file)
        return fail(error, "cannot write " + output);
    return true;
}

} // namespace

bool compressFile(const std::string& input, const std::string& output,
                  const CompressSettings& settings, CompressReport& report, std::string& error) {
    if (!(settings.epsilon > 0.0f) || !std::isfinite(settings.epsilon)) {
        return fail(error, "epsilon must be positive and finite");
    }
    std::vector<std::uint8_t> sourceBytes;
    if (!readBytes(input, sourceBytes, error))
        return false;
    std::unique_ptr<anim::Clip> decoded = anim::decodeClip(sourceBytes, &error);
    if (!decoded)
        return fail(error, "cannot decode " + input + ": " + error);
    const anim::BoneLocalClip* source = dynamic_cast<const anim::BoneLocalClip*>(decoded.get());
    if (source == nullptr)
        return fail(error, "animation compression requires a BoneLocal clip");

    std::size_t originalKeys = 0;
    std::size_t reducedKeys = 0;
    float effectiveEpsilon = settings.epsilon;
    float maxError = 0.0f;
    std::uint32_t attempts = 0;
    std::unique_ptr<anim::BoneLocalClip> reduced;
    const std::uint32_t maxAttempts =
        settings.adaptiveEpsilon ? std::max(1u, settings.maxAdaptiveAttempts) : 1u;
    for (attempts = 1; attempts <= maxAttempts; ++attempts) {
        reduced = reduceClip(*source, effectiveEpsilon, originalKeys, reducedKeys);
        maxError = clipMaxError(*source, *reduced);
        if (!settings.verify || maxError <= effectiveEpsilon + kVerifySlack) {
            break;
        }
        if (!settings.adaptiveEpsilon || attempts == maxAttempts) {
            return fail(error, "keyframe reduction exceeded epsilon (max error " +
                                   std::to_string(maxError) + " > " +
                                   std::to_string(effectiveEpsilon) + ")");
        }
        effectiveEpsilon *= std::clamp(settings.adaptiveEpsilonStep, 0.1f, 0.99f);
    }

    std::vector<std::uint8_t> payload = anim::encodeClip(*reduced, &error);
    if (payload.empty())
        return fail(error, "cannot encode reduced clip: " + error);
    if (payload.size() > kMaxPayloadBytes)
        return fail(error, "compressed payload is too large");

    std::vector<std::uint8_t> storedPayload = payload;
    std::size_t chunkCount = 1;
    Header header;
    if (settings.chunkBytes > 0 && payload.size() > settings.chunkBytes) {
        std::vector<hbn::animation::abh::Chunk> chunks;
        std::vector<std::byte> chunked = hbn::animation::abh::buildChunkedPayload(
            byteView(payload), settings.chunkBytes, chunks);
        if (chunked.empty())
            return fail(error, "cannot build animation chunk table");
        storedPayload.assign(reinterpret_cast<const std::uint8_t*>(chunked.data()),
                             reinterpret_cast<const std::uint8_t*>(chunked.data()) +
                                 chunked.size());
        chunkCount = chunks.size();
        header.flags |= hbn::animation::abh::kFlagChunkedPayload;
    }
    if (storedPayload.size() > kMaxPayloadBytes)
        return fail(error, "compressed payload is too large");

    header.sourceHash = hashBytes(sourceBytes);
    header.sourceBytes = sourceBytes.size();
    header.payloadBytes = storedPayload.size();
    header.originalKeys = originalKeys;
    header.reducedKeys = reducedKeys;
    header.epsilon = effectiveEpsilon;
    header.payloadHash = hashBytes(storedPayload);
    if (!writePayload(output, header, storedPayload, error))
        return false;

    report = CompressReport{};
    report.sourceHash = header.sourceHash;
    report.sourceBytes = sourceBytes.size();
    report.payloadBytes = storedPayload.size();
    report.originalKeys = originalKeys;
    report.reducedKeys = reducedKeys;
    report.chunkCount = chunkCount;
    report.maxError = maxError;
    report.epsilon = effectiveEpsilon;
    report.requestedEpsilon = settings.epsilon;
    report.attempts = attempts;
    return true;
}

bool decompressFile(const std::string& input, const std::string& output, CompressReport& report,
                    std::string& error) {
    std::ifstream file(input, std::ios::binary);
    if (!file)
        return fail(error, "cannot open " + input);
    Header header;
    if (!readHeader(file, header, error))
        return false;
    if (header.payloadBytes > kMaxPayloadBytes ||
        header.payloadBytes > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return fail(error, "compressed payload is too large");
    }
    std::vector<std::uint8_t> payload(static_cast<std::size_t>(header.payloadBytes));
    file.read(reinterpret_cast<char*>(payload.data()),
              static_cast<std::streamsize>(payload.size()));
    if (!file)
        return fail(error, "compressed payload is truncated");
    if (hashBytes(payload) != header.payloadHash) {
        return fail(error, "compressed payload hash mismatch");
    }
    if ((header.flags & ~hbn::animation::abh::kFlagChunkedPayload) != 0)
        return fail(error, "unsupported animation compression flags");
    std::vector<std::uint8_t> decodedPayload = payload;
    std::size_t chunkCount = 1;
    if ((header.flags & hbn::animation::abh::kFlagChunkedPayload) != 0) {
        chunkCount = hbn::animation::abh::chunkCount(byteView(payload));
        std::vector<std::byte> assembled =
            hbn::animation::abh::assembleChunkedPayload(byteView(payload), error);
        if (assembled.empty())
            return fail(error, "compressed animation chunk table is invalid");
        decodedPayload.assign(reinterpret_cast<const std::uint8_t*>(assembled.data()),
                              reinterpret_cast<const std::uint8_t*>(assembled.data()) +
                                  assembled.size());
    }
    std::unique_ptr<anim::Clip> decoded = anim::decodeClip(decodedPayload, &error);
    if (!decoded)
        return fail(error, "compressed payload cannot be decoded: " + error);
    if (!createParentDirectories(output, error))
        return false;
    std::ofstream out(output, std::ios::binary);
    if (!out)
        return fail(error, "cannot open " + output);
    out.write(reinterpret_cast<const char*>(decodedPayload.data()),
              static_cast<std::streamsize>(decodedPayload.size()));
    if (!out)
        return fail(error, "cannot write " + output);

    report = CompressReport{};
    report.sourceHash = header.sourceHash;
    report.sourceBytes = static_cast<std::size_t>(header.sourceBytes);
    report.payloadBytes = payload.size();
    report.originalKeys = static_cast<std::size_t>(header.originalKeys);
    report.reducedKeys = static_cast<std::size_t>(header.reducedKeys);
    report.chunkCount = chunkCount;
    report.epsilon = header.epsilon;
    return true;
}

bool readInfo(const std::string& input, AbhInfo& info, std::string& error) {
    std::ifstream file(input, std::ios::binary);
    if (!file)
        return fail(error, "cannot open " + input);
    Header header;
    if (!readHeader(file, header, error))
        return false;
    info = AbhInfo{};
    info.sourceHash = header.sourceHash;
    info.payloadHash = header.payloadHash;
    info.sourceBytes = static_cast<std::size_t>(header.sourceBytes);
    info.payloadBytes = static_cast<std::size_t>(header.payloadBytes);
    info.originalKeys = static_cast<std::size_t>(header.originalKeys);
    info.reducedKeys = static_cast<std::size_t>(header.reducedKeys);
    info.chunkCount = 1;
    if ((header.flags & hbn::animation::abh::kFlagChunkedPayload) != 0) {
        std::array<std::byte, 4> table{};
        file.read(reinterpret_cast<char*>(table.data()),
                  static_cast<std::streamsize>(table.size()));
        if (file.gcount() != static_cast<std::streamsize>(table.size()))
            return fail(error, "animation chunk table is truncated");
        info.chunkCount = hbn::animation::abh::chunkCount(table);
        if (info.chunkCount == 0)
            return fail(error, "animation chunk table is invalid");
    }
    info.epsilon = header.epsilon;
    return true;
}

} // namespace hbn::anim_compress
