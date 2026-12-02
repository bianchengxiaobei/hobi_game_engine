#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "AnimCompress.h"
#include "anim/clip/ClipIO.h"
#include "anim/core/Hash.h"

namespace {

anim::BoneLocalClip makeClip() {
    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    clip.looping = true;
    clip.averageSpeed = 2.0f;
    clip.markers.push_back(anim::EventMarker{0.25f, anim::hashString("step")});

    anim::PropertyChannel property;
    property.attribute = anim::hashString("Speed");
    for (int index = 0; index <= 10; ++index) {
        const float time = static_cast<float>(index) / 10.0f;
        property.curve.keys.push_back(anim::Keyframe{time, 1.0f, 0.0f, 0.0f});
    }
    clip.properties.push_back(property);

    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.hasRotation = 1;
    for (int index = 0; index <= 10; ++index) {
        const float time = static_cast<float>(index) / 10.0f;
        channel.position[0].keys.push_back(anim::Keyframe{time, 0.0f, 0.0f, 0.0f});
        channel.position[1].keys.push_back(anim::Keyframe{time, 1.0f, 0.0f, 0.0f});
        channel.position[2].keys.push_back(anim::Keyframe{time, 0.0f, 0.0f, 0.0f});
        channel.rotation[0].keys.push_back(anim::Keyframe{time, 0.0f, 0.0f, 0.0f});
        channel.rotation[1].keys.push_back(anim::Keyframe{time, 0.0f, 0.0f, 0.0f});
        channel.rotation[2].keys.push_back(anim::Keyframe{time, 0.0f, 0.0f, 0.0f});
        channel.rotation[3].keys.push_back(anim::Keyframe{time, 1.0f, 0.0f, 0.0f});
    }
    clip.channels.push_back(channel);
    return clip;
}

void writeBytes(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file.good());
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
}

std::vector<std::uint8_t> readBytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return {};
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file),
                                     std::istreambuf_iterator<char>());
}

} // namespace

TEST_CASE("animation compression reduces curves and roundtrips") {
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "hbn_anim_compress_test";
    std::error_code directoryError;
    std::filesystem::remove_all(directory, directoryError);
    std::filesystem::create_directories(directory, directoryError);
    REQUIRE_FALSE(static_cast<bool>(directoryError));

    const std::filesystem::path sourcePath = directory / "source.ab";
    const std::filesystem::path compressedPath = directory / "source.abh";
    const std::filesystem::path restoredPath = directory / "restored.ab";
    const std::vector<std::uint8_t> sourceBytes = anim::encodeClip(makeClip());
    REQUIRE_FALSE(sourceBytes.empty());
    writeBytes(sourcePath, sourceBytes);

    hbn::anim_compress::CompressSettings settings;
    settings.epsilon = 1.0e-3f;
    settings.chunkBytes = 128;
    hbn::anim_compress::CompressReport report;
    std::string error;
    REQUIRE_MESSAGE(hbn::anim_compress::compressFile(sourcePath.string(), compressedPath.string(),
                                                     settings, report, error),
                    error);
    CHECK(report.sourceBytes == sourceBytes.size());
    CHECK(report.originalKeys > report.reducedKeys);
    CHECK(report.reducedKeys >= 2);
    CHECK(report.chunkCount > 1);
    CHECK(report.maxError <= settings.epsilon);
    CHECK(std::filesystem::exists(compressedPath));

    hbn::anim_compress::AbhInfo info;
    REQUIRE_MESSAGE(hbn::anim_compress::readInfo(compressedPath.string(), info, error), error);
    CHECK(info.sourceBytes == report.sourceBytes);
    CHECK(info.payloadBytes == report.payloadBytes);
    CHECK(info.originalKeys == report.originalKeys);
    CHECK(info.reducedKeys == report.reducedKeys);
    CHECK(info.chunkCount == report.chunkCount);
    CHECK(info.epsilon == doctest::Approx(settings.epsilon));

    hbn::anim_compress::CompressReport restoreReport;
    REQUIRE_MESSAGE(hbn::anim_compress::decompressFile(compressedPath.string(),
                                                       restoredPath.string(), restoreReport, error),
                    error);
    CHECK(restoreReport.payloadBytes == report.payloadBytes);
    CHECK(restoreReport.chunkCount == report.chunkCount);
    const std::vector<std::uint8_t> restoredBytes = readBytes(restoredPath);
    std::unique_ptr<anim::Clip> decoded = anim::decodeClip(restoredBytes, &error);
    REQUIRE(decoded != nullptr);
    const anim::BoneLocalClip* restored = dynamic_cast<const anim::BoneLocalClip*>(decoded.get());
    REQUIRE(restored != nullptr);
    CHECK(restored->length == doctest::Approx(1.0f));
    CHECK(restored->looping);
    CHECK(restored->markers.size() == 1);
    CHECK(restored->properties.size() == 1);
    REQUIRE(restored->channels.size() == 1);
    CHECK(restored->channels[0].position[1].keys.size() == 2);
}

TEST_CASE("animation compression rejects invalid input") {
    hbn::anim_compress::CompressSettings settings;
    settings.epsilon = 0.0f;
    hbn::anim_compress::CompressReport report;
    std::string error;
    CHECK_FALSE(
        hbn::anim_compress::compressFile("missing.ab", "missing.abh", settings, report, error));
    CHECK_FALSE(error.empty());

    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "hbn_anim_compress_bad";
    std::error_code directoryError;
    std::filesystem::create_directories(directory, directoryError);
    const std::filesystem::path compressedPath = directory / "bad.abh";
    std::vector<std::uint8_t> bytes = {1, 2, 3, 4};
    writeBytes(compressedPath, bytes);
    hbn::anim_compress::AbhInfo info;
    CHECK_FALSE(hbn::anim_compress::readInfo(compressedPath.string(), info, error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("animation compression detects a corrupted payload") {
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "hbn_anim_compress_corrupt";
    std::error_code directoryError;
    std::filesystem::remove_all(directory, directoryError);
    std::filesystem::create_directories(directory, directoryError);
    REQUIRE_FALSE(static_cast<bool>(directoryError));

    const std::filesystem::path sourcePath = directory / "source.ab";
    const std::filesystem::path compressedPath = directory / "source.abh";
    const std::filesystem::path corruptedPath = directory / "corrupted.abh";
    const std::filesystem::path restoredPath = directory / "restored.ab";
    const std::vector<std::uint8_t> sourceBytes = anim::encodeClip(makeClip());
    writeBytes(sourcePath, sourceBytes);

    hbn::anim_compress::CompressSettings settings;
    hbn::anim_compress::CompressReport report;
    std::string error;
    REQUIRE_MESSAGE(hbn::anim_compress::compressFile(sourcePath.string(), compressedPath.string(),
                                                     settings, report, error),
                    error);
    std::vector<std::uint8_t> bytes = readBytes(compressedPath);
    REQUIRE(bytes.size() > 1);
    bytes.back() ^= 0x5au;
    writeBytes(corruptedPath, bytes);
    CHECK_FALSE(hbn::anim_compress::decompressFile(corruptedPath.string(), restoredPath.string(),
                                                   report, error));
    CHECK_FALSE(error.empty());
}
