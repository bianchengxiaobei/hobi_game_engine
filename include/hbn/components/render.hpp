#pragma once

#if defined(HBN_HAS_HBG)

#include <ecs/components.h>

namespace hbn::components {

using hbg::ecs::BlendShapeWeights;
using hbg::ecs::BlendWeightBufferIndex;
using hbg::ecs::BuiltinMaterialPropertyUnity_LODFade;
using hbg::ecs::BuiltinMaterialPropertyUnity_MatrixPreviousM;
using hbg::ecs::DeformedMeshIndex;
using hbg::ecs::DepthSortedTag;
using hbg::ecs::DisableRendering;
using hbg::ecs::FrozenRenderSceneTag;
using hbg::ecs::HDRPMaterialPropertyAlphaCutoff;
using hbg::ecs::HDRPMaterialPropertyBaseColor;
using hbg::ecs::HDRPMaterialPropertyEmissiveColor;
using hbg::ecs::HDRPMaterialPropertyMetallic;
using hbg::ecs::HDRPMaterialPropertySmoothness;
using hbg::ecs::LocalToWorld;
using hbg::ecs::LODGroupWorldReferencePoint;
using hbg::ecs::LODRange;
using hbg::ecs::LODWorldReferencePoint;
using hbg::ecs::MaterialMeshInfo;
using hbg::ecs::MeshLODComponent;
using hbg::ecs::MeshLODGroupComponent;
using hbg::ecs::MotionVectorGenerationMode;
using hbg::ecs::MotionVectorsTag;
using hbg::ecs::PreviousLocalToWorld;
using hbg::ecs::RenderBounds;
using hbg::ecs::RenderFilterSettings;
using hbg::ecs::RootLODRange;
using hbg::ecs::RootLODWorldReferencePoint;
using hbg::ecs::ShadowCastingMode;
using hbg::ecs::SkinAssetHandle;
using hbg::ecs::SkinMatrixBufferIndex;
using hbg::ecs::StaticTag;
using hbg::ecs::WorldRenderBounds;

} // namespace hbn::components

#endif
