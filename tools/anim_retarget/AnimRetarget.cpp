#include "AnimRetarget.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>

#include "AbWriter.h"
#include "AnimConverter.h"
#include "AvatarBuilder.h"
#include "AvatarLoader.h"
#include "SkeletonLoader.h"
#include "anim/clip/ClipIO.h"
#include "anim/integration/Json.h"
#include "anim/skeleton/Pose.h"

namespace hbn::anim_retarget {
namespace {

constexpr float kVerifyTranslationTolerance = 1.0e-4f;
constexpr float kVerifyRotationToleranceDegrees = 0.05f;
constexpr float kVerifyScaleTolerance = 1.0e-4f;

std::string lowercaseExtension(const std::string& path) {
    std::string extension = std::filesystem::path(path).extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    return extension;
}

bool readBytes(const std::string& path, std::vector<std::uint8_t>& bytes, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open " + path;
        return false;
    }
    bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (bytes.empty()) {
        error = "empty file: " + path;
        return false;
    }
    return true;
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

bool hashFile(const std::string& path, std::string& hash, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open " + path;
        return false;
    }
    std::uint64_t value = 14695981039346656037ull;
    char buffer[8192];
    while (file) {
        file.read(buffer, sizeof(buffer));
        const std::streamsize count = file.gcount();
        for (std::streamsize index = 0; index < count; ++index) {
            value ^= static_cast<unsigned char>(buffer[index]);
            value *= 1099511628211ull;
        }
    }
    if (!file.eof()) {
        error = "cannot read " + path;
        return false;
    }
    std::ostringstream stream;
    stream << std::hex << std::setfill('0') << std::setw(16) << value;
    hash = stream.str();
    return true;
}

std::string manifestPathString(const std::string& manifest, const std::string& file) {
    const std::filesystem::path manifestPath(manifest);
    std::filesystem::path base = manifestPath.parent_path();
    if (base.empty()) {
        std::error_code currentError;
        base = std::filesystem::current_path(currentError);
    }
    const std::filesystem::path target(file);
    std::error_code relativeError;
    const std::filesystem::path relative = std::filesystem::relative(target, base, relativeError);
    if (!relativeError && !relative.empty())
        return relative.generic_string();
    std::error_code absoluteError;
    const std::filesystem::path absolute = std::filesystem::absolute(target, absoluteError);
    return absoluteError ? target.generic_string() : absolute.generic_string();
}

void writeJsonString(std::ofstream& file, const std::string& value) {
    static constexpr char kHex[] = "0123456789abcdef";
    file << '"';
    for (const char character : value) {
        const unsigned char code = static_cast<unsigned char>(character);
        switch (character) {
        case '"':
            file << "\\\"";
            break;
        case '\\':
            file << "\\\\";
            break;
        case '\b':
            file << "\\b";
            break;
        case '\f':
            file << "\\f";
            break;
        case '\n':
            file << "\\n";
            break;
        case '\r':
            file << "\\r";
            break;
        case '\t':
            file << "\\t";
            break;
        default:
            if (code < 0x20) {
                file << "\\u00" << kHex[(code >> 4) & 0x0fu] << kHex[code & 0x0fu];
            } else {
                file << character;
            }
            break;
        }
    }
    file << '"';
}

bool writeTargetSkeleton(const std::string& path, const anim::converter::SkeletonAsset& skeleton,
                         std::string& error) {
    if (!createParentDirectories(path, error))
        return false;
    std::ofstream file(path);
    if (!file) {
        error = "cannot open " + path;
        return false;
    }
    file << std::setprecision(9);
    file << "{\n  \"version\": 1,\n  \"bones\": [\n";
    for (std::size_t index = 0; index < skeleton.skeleton.bones.size(); ++index) {
        const anim::Bone& bone = skeleton.skeleton.bones[index];
        const anim::Vec4 rotation = anim::quatToXYZW(bone.restLocal.rotation);
        file << "    {\"name\": ";
        writeJsonString(file, skeleton.boneNames[index]);
        file << ", \"parent\": " << bone.parent << ", \"translation\": ["
             << bone.restLocal.translation.x << ", " << bone.restLocal.translation.y << ", "
             << bone.restLocal.translation.z << "], \"rotation\": [" << rotation.x << ", "
             << rotation.y << ", " << rotation.z << ", " << rotation.w << "], \"scale\": ["
             << bone.restLocal.scale.x << ", " << bone.restLocal.scale.y << ", "
             << bone.restLocal.scale.z << "]}"
             << (index + 1 == skeleton.skeleton.bones.size() ? "\n" : ",\n");
    }
    file << "  ]\n}\n";
    if (!file) {
        error = "cannot write " + path;
        return false;
    }
    return true;
}

std::unique_ptr<anim::Clip> loadSourceClip(const std::string& path,
                                           const anim::converter::SkeletonAsset& skeleton,
                                           const anim::converter::AvatarConfig& avatar,
                                           std::string& error) {
    const std::string extension = lowercaseExtension(path);
    if (extension == ".ab") {
        std::vector<std::uint8_t> bytes;
        if (!readBytes(path, bytes, error))
            return nullptr;
        std::unique_ptr<anim::Clip> clip = anim::decodeClip(bytes, &error);
        if (!clip)
            error = "cannot decode " + path + ": " + error;
        return clip;
    }
    if (extension == ".anim") {
        anim::converter::ConvertOptions options;
        options.skeleton = &skeleton;
        options.avatar = &avatar;
        anim::converter::ConvertResult result = anim::converter::convertFile(path, options);
        if (!result.ok()) {
            error = result.error.empty() ? "cannot convert " + path : result.error;
            return nullptr;
        }
        return std::move(result.clip);
    }
    error = "unsupported source clip extension (expected .ab or .anim): " + path;
    return nullptr;
}

void addKey(anim::Curve& curve, float time, float value) {
    anim::Keyframe key;
    key.time = time;
    key.value = value;
    curve.keys.push_back(key);
}

void setWrap(anim::Curve& curve, anim::WrapMode wrap) {
    curve.preWrap = wrap;
    curve.postWrap = wrap;
}

std::size_t frameCount(float length, int fps) {
    if (!(length > 0.0f))
        return 0;
    const double frames = std::ceil(static_cast<double>(length) * fps);
    if (!std::isfinite(frames) || frames < 1.0)
        return 0;
    return static_cast<std::size_t>(frames);
}

float rotationErrorDegrees(const anim::Quat& left, const anim::Quat& right) {
    const anim::Quat a = anim::safeNormalize(left);
    const anim::Quat b = anim::safeNormalize(right);
    const float dot = std::clamp(std::abs(glm::dot(a, b)), 0.0f, 1.0f);
    return anim::degrees(2.0f * std::acos(dot));
}

float retargetScale(const anim::HumanoidAvatar& source, const anim::HumanoidAvatar& target,
                    float humanScale) {
    if (humanScale > 0.0f) {
        return source.hipsHeight > anim::kEpsilon ? humanScale / source.hipsHeight : 1.0f;
    }
    if (source.hipsHeight > anim::kEpsilon && target.hipsHeight > anim::kEpsilon) {
        return target.hipsHeight / source.hipsHeight;
    }
    return 1.0f;
}

bool verifyOutput(const anim::Clip& sourceClip, const anim::Skeleton& sourceSkeleton,
                  const anim::HumanoidAvatar& sourceAvatar, const anim::Skeleton& targetSkeleton,
                  const anim::HumanoidAvatar& targetAvatar, const RetargetSettings& settings,
                  const anim::BoneLocalClip& output, RetargetReport& report, std::string& error) {
    anim::Pose sourcePose;
    anim::Pose expected;
    anim::Pose actual;
    sourcePose.resizeLike(sourceSkeleton);
    expected.resizeLike(targetSkeleton);
    actual.resizeLike(targetSkeleton);

    const std::size_t frames = frameCount(sourceClip.length, settings.fps);
    for (std::size_t index = 0; index <= frames; ++index) {
        const float time = frames == 0 ? 0.0f
                                       : sourceClip.length * static_cast<float>(index) /
                                             static_cast<float>(frames);
        anim::sampleClip(sourceClip, time, sourceSkeleton, &sourceAvatar, sourcePose);
        anim::retargetHumanoidLocalPose(sourceAvatar, sourceSkeleton, sourcePose, targetAvatar,
                                        targetSkeleton, expected, settings.humanScale,
                                        settings.rootMode);
        anim::sampleClip(output, time, targetSkeleton, nullptr, actual);

        for (std::size_t bone = 0; bone < actual.local.size(); ++bone) {
            const anim::Transform& lhs = expected.local[bone];
            const anim::Transform& rhs = actual.local[bone];
            const float translation = glm::length(lhs.translation - rhs.translation);
            const float scale = glm::length(lhs.scale - rhs.scale);
            const float rotation = rotationErrorDegrees(lhs.rotation, rhs.rotation);
            report.maxTranslationError = std::max(report.maxTranslationError, translation);
            report.maxScaleError = std::max(report.maxScaleError, scale);
            report.maxRotationErrorDegrees = std::max(report.maxRotationErrorDegrees, rotation);
            if (translation > kVerifyTranslationTolerance || scale > kVerifyScaleTolerance ||
                rotation > kVerifyRotationToleranceDegrees) {
                error = "retarget verification failed at sample " + std::to_string(index) +
                        ", bone " + std::to_string(bone);
                return false;
            }
        }
    }
    return true;
}

} // namespace

bool retargetClip(const anim::Clip& sourceClip, const anim::Skeleton& sourceSkeleton,
                  const anim::HumanoidAvatar& sourceAvatar, const anim::Skeleton& targetSkeleton,
                  const anim::HumanoidAvatar& targetAvatar, const RetargetSettings& settings,
                  std::unique_ptr<anim::BoneLocalClip>& output, RetargetReport& report,
                  std::string& error) {
    if (settings.fps <= 0) {
        error = "fps must be positive";
        return false;
    }
    if (sourceSkeleton.empty()) {
        error = "source skeleton is empty";
        return false;
    }
    if (targetSkeleton.empty()) {
        error = "target skeleton is empty";
        return false;
    }
    if (!sourceAvatar.hasBone(anim::HumanBone::Hips)) {
        error = "source avatar requires a Hips bone";
        return false;
    }
    if (!targetAvatar.hasBone(anim::HumanBone::Hips)) {
        error = "target avatar requires a Hips bone";
        return false;
    }
    if (!std::isfinite(sourceClip.length) || sourceClip.length < 0.0f) {
        error = "source clip has an invalid length";
        return false;
    }

    const std::size_t frames = frameCount(sourceClip.length, settings.fps);
    std::vector<float> times;
    times.reserve(frames + 1);
    for (std::size_t index = 0; index <= frames; ++index) {
        const float time = frames == 0 ? 0.0f
                                       : sourceClip.length * static_cast<float>(index) /
                                             static_cast<float>(frames);
        times.push_back(time);
    }

    std::unique_ptr<anim::BoneLocalClip> result = std::make_unique<anim::BoneLocalClip>();
    result->length = sourceClip.length;
    result->looping = sourceClip.looping;
    result->averageSpeed =
        sourceClip.averageSpeed * retargetScale(sourceAvatar, targetAvatar, settings.humanScale);
    result->markers = sourceClip.markers;
    result->properties = sourceClip.properties;
    result->channels.resize(static_cast<std::size_t>(targetSkeleton.boneCount()));

    const anim::WrapMode wrap =
        sourceClip.looping ? anim::WrapMode::Loop : anim::WrapMode::ClampForever;
    for (std::size_t bone = 0; bone < result->channels.size(); ++bone) {
        anim::BoneChannel& channel = result->channels[bone];
        channel.boneIndex = static_cast<std::int32_t>(bone);
        channel.hasPosition = 1;
        channel.hasRotation = 1;
        channel.hasScale = 1;
        for (anim::Curve& curve : channel.position)
            setWrap(curve, wrap);
        for (anim::Curve& curve : channel.rotation)
            setWrap(curve, wrap);
        for (anim::Curve& curve : channel.scale)
            setWrap(curve, wrap);
        for (anim::Curve& curve : channel.position)
            curve.keys.reserve(times.size());
        for (anim::Curve& curve : channel.rotation)
            curve.keys.reserve(times.size());
        for (anim::Curve& curve : channel.scale)
            curve.keys.reserve(times.size());
    }

    anim::Pose sourcePose;
    anim::Pose targetPose;
    sourcePose.resizeLike(sourceSkeleton);
    targetPose.resizeLike(targetSkeleton);

    for (float time : times) {
        anim::sampleClip(sourceClip, time, sourceSkeleton, &sourceAvatar, sourcePose);
        anim::retargetHumanoidLocalPose(sourceAvatar, sourceSkeleton, sourcePose, targetAvatar,
                                        targetSkeleton, targetPose, settings.humanScale,
                                        settings.rootMode);

        for (std::size_t bone = 0; bone < result->channels.size(); ++bone) {
            anim::BoneChannel& channel = result->channels[bone];
            const anim::Transform& transform = targetPose.local[bone];
            addKey(channel.position[0], time, transform.translation.x);
            addKey(channel.position[1], time, transform.translation.y);
            addKey(channel.position[2], time, transform.translation.z);
            addKey(channel.rotation[0], time, transform.rotation.x);
            addKey(channel.rotation[1], time, transform.rotation.y);
            addKey(channel.rotation[2], time, transform.rotation.z);
            addKey(channel.rotation[3], time, transform.rotation.w);
            addKey(channel.scale[0], time, transform.scale.x);
            addKey(channel.scale[1], time, transform.scale.y);
            addKey(channel.scale[2], time, transform.scale.z);
        }
    }

    report.sampleCount = times.size();
    report.boneCount = static_cast<std::size_t>(targetSkeleton.boneCount());
    output = std::move(result);
    return true;
}

namespace {

const char* rootModeName(anim::HumanoidRootMode mode) {
    return mode == anim::HumanoidRootMode::MassCenter ? "mass-center" : "hips";
}

bool writeManifest(const RetargetFileOptions& options, const RetargetReport& report,
                   bool skeletonGenerated, std::string& error) {
    const std::string targetSkeletonPath =
        skeletonGenerated ? options.skeletonOutput : options.targetSkeleton;
    const std::string inputs[] = {
        options.sourceClip, options.sourceSkeleton, options.sourceAvatar,
        targetSkeletonPath, options.targetAvatar,   options.output,
    };
    std::string hashes[6];
    for (std::size_t index = 0; index < 6; ++index) {
        if (!hashFile(inputs[index], hashes[index], error))
            return false;
    }

    if (!createParentDirectories(options.manifest, error))
        return false;
    std::ofstream file(options.manifest);
    if (!file) {
        error = "cannot open " + options.manifest;
        return false;
    }
    file << std::setprecision(9);
    file << "{\n  \"version\": 1,\n  \"tool\": \"hbn_anim_retarget\",\n";
    file << "  \"source\": {\n    \"clip\": ";
    writeJsonString(file, manifestPathString(options.manifest, options.sourceClip));
    file << ",\n    \"clipHash\": ";
    writeJsonString(file, hashes[0]);
    file << ",\n    \"skeleton\": ";
    writeJsonString(file, manifestPathString(options.manifest, options.sourceSkeleton));
    file << ",\n    \"skeletonHash\": ";
    writeJsonString(file, hashes[1]);
    file << ",\n    \"avatar\": ";
    writeJsonString(file, manifestPathString(options.manifest, options.sourceAvatar));
    file << ",\n    \"avatarHash\": ";
    writeJsonString(file, hashes[2]);
    file << "\n  },\n  \"target\": {\n    \"skeleton\": ";
    writeJsonString(file, manifestPathString(options.manifest, targetSkeletonPath));
    file << ",\n    \"skeletonHash\": ";
    writeJsonString(file, hashes[3]);
    file << ",\n    \"skeletonGenerated\": " << (skeletonGenerated ? "true" : "false");
    file << ",\n    \"avatar\": ";
    writeJsonString(file, manifestPathString(options.manifest, options.targetAvatar));
    file << ",\n    \"avatarHash\": ";
    writeJsonString(file, hashes[4]);
    file << ",\n    \"clip\": ";
    writeJsonString(file, manifestPathString(options.manifest, options.output));
    file << ",\n    \"clipHash\": ";
    writeJsonString(file, hashes[5]);
    file << "\n  },\n  \"settings\": {\n    \"fps\": " << options.settings.fps
         << ",\n    \"humanScale\": " << options.settings.humanScale << ",\n    \"rootMode\": ";
    writeJsonString(file, rootModeName(options.settings.rootMode));
    file << "\n  },\n  \"report\": {\n    \"samples\": " << report.sampleCount
         << ",\n    \"bones\": " << report.boneCount
         << ",\n    \"maxTranslationError\": " << report.maxTranslationError
         << ",\n    \"maxRotationErrorDegrees\": " << report.maxRotationErrorDegrees
         << ",\n    \"maxScaleError\": " << report.maxScaleError
         << "\n  },\n  \"verified\": " << (options.verify ? "true" : "false") << "\n}\n";
    if (!file) {
        error = "cannot write " + options.manifest;
        return false;
    }
    return true;
}

} // namespace

bool retargetFile(const RetargetFileOptions& options, RetargetReport& report, std::string& error) {
    if (options.sourceClip.empty()) {
        error = "source clip path is empty";
        return false;
    }
    if (options.sourceSkeleton.empty()) {
        error = "source skeleton path is empty";
        return false;
    }
    if (options.sourceAvatar.empty()) {
        error = "source avatar path is empty";
        return false;
    }
    if (options.targetSkeleton.empty()) {
        error = "target skeleton path is empty";
        return false;
    }
    if (options.targetAvatar.empty()) {
        error = "target avatar path is empty";
        return false;
    }
    if (options.output.empty()) {
        error = "output path is empty";
        return false;
    }

    anim::converter::SkeletonAsset sourceSkeleton;
    if (!anim::converter::loadSkeletonFile(options.sourceSkeleton, sourceSkeleton, error)) {
        return false;
    }
    anim::converter::SkeletonAsset targetSkeleton;
    if (!anim::converter::loadSkeletonFile(options.targetSkeleton, targetSkeleton, error)) {
        return false;
    }
    anim::converter::AvatarConfig sourceConfig;
    if (!anim::converter::loadAvatarFile(options.sourceAvatar, sourceConfig, error)) {
        return false;
    }
    anim::converter::AvatarConfig targetConfig;
    if (!anim::converter::loadAvatarFile(options.targetAvatar, targetConfig, error)) {
        return false;
    }

    anim::HumanoidAvatar sourceAvatar;
    if (!anim::converter::buildHumanoidAvatar(sourceSkeleton, sourceConfig, sourceAvatar, error)) {
        return false;
    }
    anim::HumanoidAvatar targetAvatar;
    if (!anim::converter::buildHumanoidAvatar(targetSkeleton, targetConfig, targetAvatar, error)) {
        return false;
    }

    std::unique_ptr<anim::Clip> sourceClip =
        loadSourceClip(options.sourceClip, sourceSkeleton, sourceConfig, error);
    if (!sourceClip)
        return false;

    std::unique_ptr<anim::BoneLocalClip> output;
    if (!retargetClip(*sourceClip, sourceSkeleton.skeleton, sourceAvatar, targetSkeleton.skeleton,
                      targetAvatar, options.settings, output, report, error)) {
        return false;
    }

    if (!createParentDirectories(options.output, error))
        return false;
    if (!anim::converter::writeAbFile(*output, options.output, error))
        return false;

    if (options.verify) {
        std::vector<std::uint8_t> bytes;
        if (!readBytes(options.output, bytes, error))
            return false;
        std::unique_ptr<anim::Clip> decoded = anim::decodeClip(bytes, &error);
        if (!decoded) {
            error = "cannot decode output " + options.output + ": " + error;
            return false;
        }
        const anim::BoneLocalClip* decodedBoneClip =
            dynamic_cast<const anim::BoneLocalClip*>(decoded.get());
        if (!decodedBoneClip) {
            error = "output is not a BoneLocal clip";
            return false;
        }
        if (!verifyOutput(*sourceClip, sourceSkeleton.skeleton, sourceAvatar,
                          targetSkeleton.skeleton, targetAvatar, options.settings, *decodedBoneClip,
                          report, error)) {
            return false;
        }
    }

    const bool skeletonGenerated = !options.skeletonOutput.empty();
    if (skeletonGenerated && !writeTargetSkeleton(options.skeletonOutput, targetSkeleton, error)) {
        return false;
    }
    if (!options.manifest.empty() && !writeManifest(options, report, skeletonGenerated, error)) {
        return false;
    }
    return true;
}

namespace {

bool readTextFile(const std::string& path, std::string& text, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open " + path;
        return false;
    }
    text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (text.empty()) {
        error = "empty file: " + path;
        return false;
    }
    return true;
}

const anim::json::Value* findObject(const anim::json::Value& object, const char* key,
                                    std::string& error) {
    const anim::json::Value* value = object.find(key);
    if (value == nullptr || !value->isObject()) {
        error = std::string("manifest field is not an object: ") + key;
        return nullptr;
    }
    return value;
}

bool findString(const anim::json::Value& object, const char* key, std::string& output,
                std::string& error) {
    const anim::json::Value* value = object.find(key);
    if (value == nullptr || !value->isString()) {
        error = std::string("manifest field is not a string: ") + key;
        return false;
    }
    output = value->text;
    return true;
}

bool findNumber(const anim::json::Value& object, const char* key, double& output,
                std::string& error) {
    const anim::json::Value* value = object.find(key);
    if (value == nullptr || !value->isNumber()) {
        error = std::string("manifest field is not a number: ") + key;
        return false;
    }
    output = value->number;
    return true;
}

std::filesystem::path resolvePath(const std::filesystem::path& base, const std::string& path) {
    const std::filesystem::path resolved(path);
    return resolved.is_absolute() ? resolved : base / resolved;
}

bool verifyHash(const anim::json::Value& object, const char* key, const std::filesystem::path& file,
                std::string& error) {
    std::string expected;
    if (!findString(object, key, expected, error))
        return false;
    std::string actual;
    if (!hashFile(file.string(), actual, error))
        return false;
    if (actual != expected) {
        error = "manifest hash mismatch: " + file.string();
        return false;
    }
    return true;
}

} // namespace

bool validateManifest(const std::string& manifest, RetargetReport& report, std::string& error) {
    std::string text;
    if (!readTextFile(manifest, text, error))
        return false;
    anim::json::Value root;
    if (!anim::json::parse(text, root, error)) {
        error = "cannot parse manifest: " + error;
        return false;
    }
    if (!root.isObject()) {
        error = "manifest root is not an object";
        return false;
    }
    double version = 0.0;
    if (!findNumber(root, "version", version, error) || version != 1.0) {
        error = "manifest version is not 1";
        return false;
    }
    std::string tool;
    if (!findString(root, "tool", tool, error) || tool != "hbn_anim_retarget") {
        error = "manifest tool is not hbn_anim_retarget";
        return false;
    }

    const anim::json::Value* source = findObject(root, "source", error);
    if (source == nullptr)
        return false;
    const anim::json::Value* target = findObject(root, "target", error);
    if (target == nullptr)
        return false;
    const anim::json::Value* settingsValue = findObject(root, "settings", error);
    if (settingsValue == nullptr)
        return false;

    std::string sourceClipName;
    std::string sourceSkeletonName;
    std::string sourceAvatarName;
    std::string targetSkeletonName;
    std::string targetAvatarName;
    std::string targetClipName;
    if (!findString(*source, "clip", sourceClipName, error) ||
        !findString(*source, "skeleton", sourceSkeletonName, error) ||
        !findString(*source, "avatar", sourceAvatarName, error) ||
        !findString(*target, "skeleton", targetSkeletonName, error) ||
        !findString(*target, "avatar", targetAvatarName, error) ||
        !findString(*target, "clip", targetClipName, error)) {
        return false;
    }

    double fpsValue = 0.0;
    double humanScale = 0.0;
    std::string rootMode;
    if (!findNumber(*settingsValue, "fps", fpsValue, error) ||
        !findNumber(*settingsValue, "humanScale", humanScale, error) ||
        !findString(*settingsValue, "rootMode", rootMode, error)) {
        return false;
    }
    if (!(fpsValue >= 1.0 && fpsValue <= 100000.0 && std::floor(fpsValue) == fpsValue)) {
        error = "manifest fps is invalid";
        return false;
    }
    if (!(humanScale >= 0.0f) || !std::isfinite(humanScale)) {
        error = "manifest humanScale is invalid";
        return false;
    }
    RetargetSettings settings;
    settings.fps = static_cast<int>(fpsValue);
    settings.humanScale = static_cast<float>(humanScale);
    if (rootMode == "hips") {
        settings.rootMode = anim::HumanoidRootMode::Hips;
    } else if (rootMode == "mass-center") {
        settings.rootMode = anim::HumanoidRootMode::MassCenter;
    } else {
        error = "manifest rootMode is invalid";
        return false;
    }

    const std::filesystem::path base = std::filesystem::path(manifest).parent_path();
    const std::filesystem::path sourceClipPath = resolvePath(base, sourceClipName);
    const std::filesystem::path sourceSkeletonPath = resolvePath(base, sourceSkeletonName);
    const std::filesystem::path sourceAvatarPath = resolvePath(base, sourceAvatarName);
    const std::filesystem::path targetSkeletonPath = resolvePath(base, targetSkeletonName);
    const std::filesystem::path targetAvatarPath = resolvePath(base, targetAvatarName);
    const std::filesystem::path targetClipPath = resolvePath(base, targetClipName);

    if (!verifyHash(*source, "clipHash", sourceClipPath, error) ||
        !verifyHash(*source, "skeletonHash", sourceSkeletonPath, error) ||
        !verifyHash(*source, "avatarHash", sourceAvatarPath, error) ||
        !verifyHash(*target, "skeletonHash", targetSkeletonPath, error) ||
        !verifyHash(*target, "avatarHash", targetAvatarPath, error) ||
        !verifyHash(*target, "clipHash", targetClipPath, error)) {
        return false;
    }

    anim::converter::SkeletonAsset sourceSkeleton;
    anim::converter::SkeletonAsset targetSkeleton;
    if (!anim::converter::loadSkeletonFile(sourceSkeletonPath.string(), sourceSkeleton, error) ||
        !anim::converter::loadSkeletonFile(targetSkeletonPath.string(), targetSkeleton, error)) {
        return false;
    }
    anim::converter::AvatarConfig sourceConfig;
    anim::converter::AvatarConfig targetConfig;
    if (!anim::converter::loadAvatarFile(sourceAvatarPath.string(), sourceConfig, error) ||
        !anim::converter::loadAvatarFile(targetAvatarPath.string(), targetConfig, error)) {
        return false;
    }
    anim::HumanoidAvatar sourceAvatar;
    anim::HumanoidAvatar targetAvatar;
    if (!anim::converter::buildHumanoidAvatar(sourceSkeleton, sourceConfig, sourceAvatar, error) ||
        !anim::converter::buildHumanoidAvatar(targetSkeleton, targetConfig, targetAvatar, error)) {
        return false;
    }

    std::unique_ptr<anim::Clip> sourceClip =
        loadSourceClip(sourceClipPath.string(), sourceSkeleton, sourceConfig, error);
    if (!sourceClip)
        return false;

    std::vector<std::uint8_t> targetBytes;
    if (!readBytes(targetClipPath.string(), targetBytes, error))
        return false;
    std::unique_ptr<anim::Clip> decoded = anim::decodeClip(targetBytes, &error);
    if (!decoded) {
        error = "cannot decode target clip: " + error;
        return false;
    }
    const anim::BoneLocalClip* targetClip = dynamic_cast<const anim::BoneLocalClip*>(decoded.get());
    if (targetClip == nullptr) {
        error = "target clip is not BoneLocal";
        return false;
    }

    report = RetargetReport{};
    report.sampleCount = frameCount(sourceClip->length, settings.fps) + 1;
    report.boneCount = static_cast<std::size_t>(targetSkeleton.skeleton.boneCount());
    return verifyOutput(*sourceClip, sourceSkeleton.skeleton, sourceAvatar, targetSkeleton.skeleton,
                        targetAvatar, settings, *targetClip, report, error);
}

} // namespace hbn::anim_retarget
