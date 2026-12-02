#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "anim/avatar/HumanoidIK.h"
#include "anim/clip/Clip.h"
#include "anim/skeleton/Skeleton.h"

namespace hbn::anim_retarget {

struct RetargetSettings {
    int fps = 30;
    float humanScale = 0.0f;
    anim::HumanoidRootMode rootMode = anim::HumanoidRootMode::Hips;
};

struct RetargetReport {
    std::size_t sampleCount = 0;
    std::size_t boneCount = 0;
    float maxTranslationError = 0.0f;
    float maxRotationErrorDegrees = 0.0f;
    float maxScaleError = 0.0f;
};

struct RetargetFileOptions {
    std::string sourceClip;
    std::string sourceSkeleton;
    std::string sourceAvatar;
    std::string targetSkeleton;
    std::string targetAvatar;
    std::string output;
    std::string skeletonOutput;
    std::string manifest;
    RetargetSettings settings;
    bool verify = true;
};

bool retargetClip(const anim::Clip& sourceClip, const anim::Skeleton& sourceSkeleton,
                  const anim::HumanoidAvatar& sourceAvatar, const anim::Skeleton& targetSkeleton,
                  const anim::HumanoidAvatar& targetAvatar, const RetargetSettings& settings,
                  std::unique_ptr<anim::BoneLocalClip>& output, RetargetReport& report,
                  std::string& error);

bool retargetFile(const RetargetFileOptions& options, RetargetReport& report, std::string& error);

bool validateManifest(const std::string& manifest, RetargetReport& report, std::string& error);

} // namespace hbn::anim_retarget
