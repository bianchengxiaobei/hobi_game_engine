#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hbn::animation {

class AnimationClip;
struct Pose;
struct Skeleton;
struct AuthoringClip;

struct HumanoidAvatarBinding {
    std::string role;
    std::string bone;
};

// Version 1 `.avatar.json` contract. The scene/asset layer parses the document
// into this POD; hbn_animation owns construction of the native runtime avatar.
struct HumanoidAvatarDesc {
    std::uint32_t version = 1;
    std::string skeleton;
    float hipsHeight = 0.0f;
    std::vector<HumanoidAvatarBinding> bones;
};

class HumanoidAvatar {
  public:
    HumanoidAvatar();
    ~HumanoidAvatar();

    HumanoidAvatar(const HumanoidAvatar&) = delete;
    HumanoidAvatar& operator=(const HumanoidAvatar&) = delete;
    HumanoidAvatar(HumanoidAvatar&&) noexcept;
    HumanoidAvatar& operator=(HumanoidAvatar&&) noexcept;

    bool valid() const noexcept;

  private:
    friend class AnimationClip;
    friend bool buildHumanoidAvatar(const Skeleton&, const HumanoidAvatarDesc&, HumanoidAvatar&,
                                    std::string*);
    friend bool bakeHumanoidClip(const AnimationClip&, const HumanoidAvatar&, const Skeleton&,
                                 float, AuthoringClip&, std::string*);

    const void* native() const noexcept;

    struct Impl;
    explicit HumanoidAvatar(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

// Missing role names or unresolved bone names fail with a descriptive error.
// The Hips role is required; other HumanBone roles may be omitted.
bool buildHumanoidAvatar(const Skeleton& skeleton, const HumanoidAvatarDesc& desc,
                         HumanoidAvatar& out, std::string* error = nullptr);

// Samples a clip through the avatar and writes a dense BoneLocal clip. The
// result can be encoded with encodeAuthoringClip and no longer needs an avatar.
bool bakeHumanoidClip(const AnimationClip& clip, const HumanoidAvatar& avatar,
                      const Skeleton& skeleton, float sampleRate, AuthoringClip& out,
                      std::string* error = nullptr);

} // namespace hbn::animation
