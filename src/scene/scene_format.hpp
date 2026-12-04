#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include <hbn/scene/scene_loader.hpp>

namespace hbn::scene::detail {

inline constexpr std::size_t kSceneEnvelopeHeaderSize = 24;

std::vector<std::byte> wrapScenePayload(std::span<const std::byte> payload,
                                        std::span<const std::byte> metadata = {});
bool unwrapScenePayload(std::span<const std::byte> bytes, std::vector<std::byte>& payload,
                        std::vector<std::byte>& metadata, std::string* error);
std::vector<std::byte> encodePrefabSourceMetadata(std::span<const ScenePrefabSourceRecord> sources);
bool decodePrefabSourceMetadata(std::span<const std::byte> metadata,
                                std::vector<ScenePrefabSourceRecord>& out, std::string* error);
std::vector<std::byte> encodeVfxEmitterMetadata(std::span<const SceneVfxEmitterRecord> emitters);
bool decodeVfxEmitterMetadata(std::span<const std::byte> metadata,
                              std::vector<SceneVfxEmitterRecord>& out, std::string* error);
std::vector<std::byte>
encodeMaterialPropertyBlockMetadata(std::span<const SceneMaterialPropertyBlockRecord> blocks);
bool decodeMaterialPropertyBlockMetadata(std::span<const std::byte> metadata,
                                         std::vector<SceneMaterialPropertyBlockRecord>& out,
                                         std::string* error);
std::vector<std::byte>
encodeAnimationBlendTreeMetadata(std::span<const SceneAnimationBlendTreeRecord> blendTrees);
bool decodeAnimationBlendTreeMetadata(std::span<const std::byte> metadata,
                                      std::vector<SceneAnimationBlendTreeRecord>& out,
                                      std::string* error);
std::vector<std::byte>
encodeAnimationGraphMetadata(std::span<const SceneAnimationGraphRecord> graphs);
bool decodeAnimationGraphMetadata(std::span<const std::byte> metadata,
                                  std::vector<SceneAnimationGraphRecord>& out, std::string* error);
std::vector<std::byte>
encodeAnimatorControllerMetadata(std::span<const SceneAnimatorControllerRecord> controllers);
bool decodeAnimatorControllerMetadata(std::span<const std::byte> metadata,
                                      std::vector<SceneAnimatorControllerRecord>& out,
                                      std::string* error);
std::vector<std::byte> encodeAnimationIKMetadata(std::span<const SceneAnimationIKRecord> iks);
bool decodeAnimationIKMetadata(std::span<const std::byte> metadata,
                               std::vector<SceneAnimationIKRecord>& out, std::string* error);
std::vector<std::byte> encodeAnimationLODMetadata(std::span<const SceneAnimationLODRecord> lods);
bool decodeAnimationLODMetadata(std::span<const std::byte> metadata,
                                std::vector<SceneAnimationLODRecord>& out, std::string* error);
std::vector<std::byte> encodeSpringBoneMetadata(std::span<const SceneSpringBoneRecord> springBones);
bool decodeSpringBoneMetadata(std::span<const std::byte> metadata,
                              std::vector<SceneSpringBoneRecord>& out, std::string* error);
std::vector<std::byte> encodeSoftBodyMetadata(std::span<const SceneSoftBodyRecord> softBodies);
bool decodeSoftBodyMetadata(std::span<const std::byte> metadata,
                            std::vector<SceneSoftBodyRecord>& out, std::string* error);
std::vector<std::byte> encodeVideoPlayerMetadata(std::span<const SceneVideoPlayerRecord> players);
bool decodeVideoPlayerMetadata(std::span<const std::byte> metadata,
                               std::vector<SceneVideoPlayerRecord>& out, std::string* error);
std::vector<std::byte>
encodeTimelinePlayerConfigMetadata(std::span<const SceneTimelinePlayerConfigRecord> configs);
bool decodeTimelinePlayerConfigMetadata(std::span<const std::byte> metadata,
                                        std::vector<SceneTimelinePlayerConfigRecord>& out,
                                        std::string* error);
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
                    std::span<const SceneMaterialPropertyBlockRecord> materialPropertyBlocks);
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
    std::vector<SceneTimelinePlayerConfigRecord>& timelineConfigs, std::string* error);

} // namespace hbn::scene::detail
