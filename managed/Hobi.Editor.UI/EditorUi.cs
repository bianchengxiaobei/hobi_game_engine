using System.Runtime.InteropServices;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace Hobi.Editor.UI;

public sealed class EditorContext
{
    public string SelectedName { get; set; } = string.Empty;
    public ulong SelectedId { get; set; }
    public int EntityCount { get; set; }
    public int Frame { get; set; }
    public bool SelectedDisabled { get; set; }
    public bool HasTransform { get; set; }
    public string PositionX { get; set; } = string.Empty;
    public string PositionY { get; set; } = string.Empty;
    public string PositionZ { get; set; } = string.Empty;
    public string RotationX { get; set; } = string.Empty;
    public string RotationY { get; set; } = string.Empty;
    public string RotationZ { get; set; } = string.Empty;
    public string ScaleX { get; set; } = string.Empty;
    public string ScaleY { get; set; } = string.Empty;
    public string ScaleZ { get; set; } = string.Empty;
    public bool HasScript { get; set; }
    public string ScriptClassName { get; set; } = string.Empty;
    public bool ScriptEnabled { get; set; }
    public string[] ScriptPropertyNames { get; set; } = [];
    public string[] ScriptPropertyTypes { get; set; } = [];
    public string[] ScriptPropertyValues { get; set; } = [];
    public bool HasMeshRenderer { get; set; }
    public string MeshGuid { get; set; } = string.Empty;
    public string MeshMaterials { get; set; } = string.Empty;
    public string MeshSubmeshMaterials { get; set; } = string.Empty;
    public bool MeshCastShadows { get; set; } = true;
    public bool MeshReceiveShadows { get; set; } = true;
    public string MeshSortingLayer { get; set; } = string.Empty;
    public string MeshSortingOrder { get; set; } = string.Empty;
    public string MeshLightLayer { get; set; } = string.Empty;
    public bool HasSpriteRenderer { get; set; }
    public string SpriteGuid { get; set; } = string.Empty;
    public string SpriteColorR { get; set; } = string.Empty;
    public string SpriteColorG { get; set; } = string.Empty;
    public string SpriteColorB { get; set; } = string.Empty;
    public string SpriteColorA { get; set; } = string.Empty;
    public bool SpriteFlipX { get; set; }
    public bool SpriteFlipY { get; set; }
    public bool SpriteAlphaClip { get; set; }
    public string SpriteAlphaCutoff { get; set; } = string.Empty;
    public string SpriteMaskInteraction { get; set; } = string.Empty;
    public string SpriteSortingLayer { get; set; } = string.Empty;
    public string SpriteSortingOrder { get; set; } = string.Empty;
    public string SpriteRendererPriority { get; set; } = string.Empty;
    public string SpriteLightLayer { get; set; } = string.Empty;
    public bool SpriteCastShadows { get; set; }
    public bool SpriteReceiveShadows { get; set; }
    public string SpriteSizeX { get; set; } = string.Empty;
    public string SpriteSizeY { get; set; } = string.Empty;
    public string SpriteDrawMode { get; set; } = string.Empty;
    public string SpriteTileMode { get; set; } = string.Empty;
    public string SpriteSortPoint { get; set; } = string.Empty;
    public bool HasSpriteMask { get; set; }
    public string SpriteMaskGuid { get; set; } = string.Empty;
    public string SpriteMaskAlphaCutoff { get; set; } = string.Empty;
    public string SpriteMaskFrontRange { get; set; } = string.Empty;
    public string SpriteMaskBackRange { get; set; } = string.Empty;
    public bool SpriteMaskEnabled { get; set; }
    public bool HasCamera { get; set; }
    public string CameraProjection { get; set; } = string.Empty;
    public string CameraYfov { get; set; } = string.Empty;
    public string CameraNear { get; set; } = string.Empty;
    public string CameraFar { get; set; } = string.Empty;
    public string CameraXmag { get; set; } = string.Empty;
    public string CameraYmag { get; set; } = string.Empty;
    public string CameraPriority { get; set; } = string.Empty;
    public string CameraCullingMask { get; set; } = string.Empty;
    public string CameraClearR { get; set; } = string.Empty;
    public string CameraClearG { get; set; } = string.Empty;
    public string CameraClearB { get; set; } = string.Empty;
    public string CameraClearA { get; set; } = string.Empty;
    public bool HasLight { get; set; }
    public string LightType { get; set; } = string.Empty;
    public string LightColorR { get; set; } = string.Empty;
    public string LightColorG { get; set; } = string.Empty;
    public string LightColorB { get; set; } = string.Empty;
    public string LightIntensity { get; set; } = string.Empty;
    public string LightRange { get; set; } = string.Empty;
    public string LightInnerCone { get; set; } = string.Empty;
    public string LightOuterCone { get; set; } = string.Empty;
    public bool LightCastShadows { get; set; }
    public string LightLayerMask { get; set; } = string.Empty;
    public bool HasAudioSource { get; set; }
    public string AudioClip { get; set; } = string.Empty;
    public string AudioBus { get; set; } = string.Empty;
    public string AudioPriority { get; set; } = string.Empty;
    public string AudioVolume { get; set; } = string.Empty;
    public string AudioPitch { get; set; } = string.Empty;
    public bool AudioLoop { get; set; }
    public bool AudioPlayOnAwake { get; set; }
    public bool AudioSpatial { get; set; }
    public string AudioMinDistance { get; set; } = string.Empty;
    public string AudioMaxDistance { get; set; } = string.Empty;
    public string AudioRolloff { get; set; } = string.Empty;
    public bool HasAudioListener { get; set; }
    public bool AudioListenerEnabled { get; set; }
    public bool HasAudioReverbZone { get; set; }
    public bool AudioReverbEnabled { get; set; }
    public string AudioReverbPreset { get; set; } = string.Empty;
    public string AudioReverbPriority { get; set; } = string.Empty;
    public string AudioReverbTransition { get; set; } = string.Empty;
    public string AudioReverbExtentX { get; set; } = string.Empty;
    public string AudioReverbExtentY { get; set; } = string.Empty;
    public string AudioReverbExtentZ { get; set; } = string.Empty;
    public bool HasVideoPlayer { get; set; }
    public string VideoAssetPath { get; set; } = string.Empty;
    public string VideoSubtitlePath { get; set; } = string.Empty;
    public string VideoClip { get; set; } = string.Empty;
    public bool VideoPlayOnAwake { get; set; }
    public bool VideoPaused { get; set; }
    public bool VideoLoop { get; set; }
    public bool VideoMuted { get; set; }
    public bool VideoMuteEmbeddedAudio { get; set; }
    public bool VideoSubtitlesEnabled { get; set; }
    public string VideoVolume { get; set; } = string.Empty;
    public string VideoPlaybackSpeed { get; set; } = string.Empty;
    public string VideoRenderMode { get; set; } = string.Empty;
    public string VideoAspectMode { get; set; } = string.Empty;
    public string VideoSurfaceX { get; set; } = string.Empty;
    public string VideoSurfaceY { get; set; } = string.Empty;
    public bool VideoDoubleSided { get; set; }
    public bool VideoReceiveScenePostProcess { get; set; }
    public string VideoSortingLayer { get; set; } = string.Empty;
    public string VideoSortingOrder { get; set; } = string.Empty;
    public string VideoRendererPriority { get; set; } = string.Empty;
    public bool HasDecal { get; set; }
    public bool DecalEnabled { get; set; }
    public string DecalAlbedo { get; set; } = string.Empty;
    public string DecalPositionX { get; set; } = string.Empty;
    public string DecalPositionY { get; set; } = string.Empty;
    public string DecalPositionZ { get; set; } = string.Empty;
    public string DecalRotationX { get; set; } = string.Empty;
    public string DecalRotationY { get; set; } = string.Empty;
    public string DecalRotationZ { get; set; } = string.Empty;
    public string DecalSizeX { get; set; } = string.Empty;
    public string DecalSizeY { get; set; } = string.Empty;
    public string DecalSizeZ { get; set; } = string.Empty;
    public string DecalColorR { get; set; } = string.Empty;
    public string DecalColorG { get; set; } = string.Empty;
    public string DecalColorB { get; set; } = string.Empty;
    public string DecalColorA { get; set; } = string.Empty;
    public string DecalOpacity { get; set; } = string.Empty;
    public string DecalLayerMask { get; set; } = string.Empty;
    public string DecalChannelMask { get; set; } = string.Empty;
    public bool HasReflectionProbe { get; set; }
    public bool ReflectionProbeEnabled { get; set; }
    public string ReflectionProbeImage { get; set; } = string.Empty;
    public string ReflectionProbePositionX { get; set; } = string.Empty;
    public string ReflectionProbePositionY { get; set; } = string.Empty;
    public string ReflectionProbePositionZ { get; set; } = string.Empty;
    public string ReflectionProbeRotationX { get; set; } = string.Empty;
    public string ReflectionProbeRotationY { get; set; } = string.Empty;
    public string ReflectionProbeRotationZ { get; set; } = string.Empty;
    public string ReflectionProbeExtentX { get; set; } = string.Empty;
    public string ReflectionProbeExtentY { get; set; } = string.Empty;
    public string ReflectionProbeExtentZ { get; set; } = string.Empty;
    public string ReflectionProbeBlendDistance { get; set; } = string.Empty;
    public string ReflectionProbeIntensity { get; set; } = string.Empty;
    public bool HasLocalFog { get; set; }
    public bool LocalFogEnabled { get; set; }
    public string LocalFogShape { get; set; } = string.Empty;
    public string LocalFogFalloff { get; set; } = string.Empty;
    public string LocalFogCenterX { get; set; } = string.Empty;
    public string LocalFogCenterY { get; set; } = string.Empty;
    public string LocalFogCenterZ { get; set; } = string.Empty;
    public string LocalFogRotationX { get; set; } = string.Empty;
    public string LocalFogRotationY { get; set; } = string.Empty;
    public string LocalFogRotationZ { get; set; } = string.Empty;
    public string LocalFogSizeX { get; set; } = string.Empty;
    public string LocalFogSizeY { get; set; } = string.Empty;
    public string LocalFogSizeZ { get; set; } = string.Empty;
    public string LocalFogAlbedoR { get; set; } = string.Empty;
    public string LocalFogAlbedoG { get; set; } = string.Empty;
    public string LocalFogAlbedoB { get; set; } = string.Empty;
    public string LocalFogMeanFreePath { get; set; } = string.Empty;
    public string LocalFogAnisotropy { get; set; } = string.Empty;
    public string LocalFogFadeStart { get; set; } = string.Empty;
    public string LocalFogFadeEnd { get; set; } = string.Empty;
    public string LocalFogMask { get; set; } = string.Empty;
    public string LocalFogMaskIntensity { get; set; } = string.Empty;
    public bool HasMorph { get; set; }
    public string MorphWeights { get; set; } = string.Empty;
    public string MorphTargets { get; set; } = string.Empty;
    public bool HasAnimation { get; set; }
    public bool AnimationPlaying { get; set; }
    public bool AnimationRootMotion { get; set; }
    public string AnimationClipCount { get; set; } = string.Empty;
    public string AnimationClipIndex { get; set; } = string.Empty;
    public string AnimationSpeed { get; set; } = string.Empty;
    public string AnimationTime { get; set; } = string.Empty;
    public string AnimationFadeDuration { get; set; } = string.Empty;
    public string AnimationFadeMode { get; set; } = string.Empty;
    public string AnimationSequenceMode { get; set; } = string.Empty;
    public bool HasAnimationBlendTree { get; set; }
    public bool BlendTreeEnabled { get; set; }
    public bool BlendTreeSynchronizePhase { get; set; }
    public string BlendTreeMode { get; set; } = string.Empty;
    public string BlendTreeParameterX { get; set; } = string.Empty;
    public string BlendTreeParameterY { get; set; } = string.Empty;
    public string BlendTreeSamples { get; set; } = string.Empty;
    public bool HasAnimationIK { get; set; }
    public bool HasAnimationRig { get; set; }
    public bool HasAnimationFootIK { get; set; }
    public bool HasAnimationHandIK { get; set; }
    public bool HasAnimationLookAtIK { get; set; }
    public string AnimationIKRigBones { get; set; } = string.Empty;
    public bool AnimationIKFootEnabled { get; set; }
    public bool AnimationIKFootUseGroundQuery { get; set; }
    public string AnimationIKFootLeft { get; set; } = string.Empty;
    public string AnimationIKFootRight { get; set; } = string.Empty;
    public string AnimationIKFootMask { get; set; } = string.Empty;
    public string AnimationIKFootStepHeight { get; set; } = string.Empty;
    public string AnimationIKFootOffset { get; set; } = string.Empty;
    public string AnimationIKFootHipOffset { get; set; } = string.Empty;
    public string AnimationIKFootWeight { get; set; } = string.Empty;
    public bool AnimationIKHandEnabled { get; set; }
    public string AnimationIKHandLeft { get; set; } = string.Empty;
    public string AnimationIKHandRight { get; set; } = string.Empty;
    public string AnimationIKHandWeight { get; set; } = string.Empty;
    public bool AnimationIKLookAtEnabled { get; set; }
    public string AnimationIKLookAtTarget { get; set; } = string.Empty;
    public string AnimationIKLookAtBodyWeight { get; set; } = string.Empty;
    public string AnimationIKLookAtHeadWeight { get; set; } = string.Empty;
    public string AnimationIKLookAtEyesWeight { get; set; } = string.Empty;
    public string AnimationIKLookAtClampWeight { get; set; } = string.Empty;
    public string AnimationIKLookAtMaxYaw { get; set; } = string.Empty;
    public string AnimationIKLookAtMaxPitch { get; set; } = string.Empty;
    public bool HasAnimationLOD { get; set; }
    public bool AnimationLODEnabled { get; set; }
    public string AnimationLODFullDistance { get; set; } = string.Empty;
    public string AnimationLODHalfDistance { get; set; } = string.Empty;
    public string AnimationLODLowDistance { get; set; } = string.Empty;
    public string AnimationLODCullDistance { get; set; } = string.Empty;
    public string AnimationLODStride { get; set; } = string.Empty;
    public bool HasRigidBody { get; set; }
    public string RigidBodyMotionType { get; set; } = string.Empty;
    public string RigidBodyMass { get; set; } = string.Empty;
    public string RigidBodyDrag { get; set; } = string.Empty;
    public string RigidBodyAngularDrag { get; set; } = string.Empty;
    public bool RigidBodyUseGravity { get; set; }
    public string RigidBodyConstraints { get; set; } = string.Empty;
    public string RigidBodyInterpolation { get; set; } = string.Empty;
    public bool HasCollider { get; set; }
    public string ColliderShape { get; set; } = string.Empty;
    public string ColliderSizeX { get; set; } = string.Empty;
    public string ColliderSizeY { get; set; } = string.Empty;
    public string ColliderSizeZ { get; set; } = string.Empty;
    public string ColliderCenterX { get; set; } = string.Empty;
    public string ColliderCenterY { get; set; } = string.Empty;
    public string ColliderCenterZ { get; set; } = string.Empty;
    public bool ColliderTrigger { get; set; }
    public bool ColliderDoubleSided { get; set; }
    public string ColliderFriction { get; set; } = string.Empty;
    public string ColliderRestitution { get; set; } = string.Empty;
    public string ColliderLayer { get; set; } = string.Empty;
    public string ColliderMask { get; set; } = string.Empty;
    public bool HasCompoundCollider { get; set; }
    public bool CompoundTrigger { get; set; }
    public string CompoundFriction { get; set; } = string.Empty;
    public string CompoundRestitution { get; set; } = string.Empty;
    public string CompoundLayer { get; set; } = string.Empty;
    public string CompoundMask { get; set; } = string.Empty;
    public string CompoundParts { get; set; } = string.Empty;
    public bool HasJoint { get; set; }
    public string JointConnected { get; set; } = string.Empty;
    public string JointKind { get; set; } = string.Empty;
    public string JointAnchorAX { get; set; } = string.Empty;
    public string JointAnchorAY { get; set; } = string.Empty;
    public string JointAnchorAZ { get; set; } = string.Empty;
    public string JointAnchorBX { get; set; } = string.Empty;
    public string JointAnchorBY { get; set; } = string.Empty;
    public string JointAnchorBZ { get; set; } = string.Empty;
    public string JointAxisX { get; set; } = string.Empty;
    public string JointAxisY { get; set; } = string.Empty;
    public string JointAxisZ { get; set; } = string.Empty;
    public string JointMinDistance { get; set; } = string.Empty;
    public string JointMaxDistance { get; set; } = string.Empty;
    public string JointMinAngle { get; set; } = string.Empty;
    public string JointMaxAngle { get; set; } = string.Empty;
    public bool HasCharacterController { get; set; }
    public string CharacterRadius { get; set; } = string.Empty;
    public string CharacterHeight { get; set; } = string.Empty;
    public string CharacterMass { get; set; } = string.Empty;
    public string CharacterMaxStrength { get; set; } = string.Empty;
    public string CharacterMaxSlope { get; set; } = string.Empty;
    public string CharacterMask { get; set; } = string.Empty;
    public bool CharacterUseGravity { get; set; }
    public bool HasNavAgent { get; set; }
    public string NavAgentType { get; set; } = string.Empty;
    public string NavAgentRadius { get; set; } = string.Empty;
    public string NavAgentHeight { get; set; } = string.Empty;
    public string NavAgentSpeed { get; set; } = string.Empty;
    public string NavAgentStoppingDistance { get; set; } = string.Empty;
    public string NavAgentAvoidance { get; set; } = string.Empty;
    public string NavAgentAreaMask { get; set; } = string.Empty;
    public bool NavAgentEnabled { get; set; }
    public bool HasNavMeshVolume { get; set; }
    public string NavMeshCenterX { get; set; } = string.Empty;
    public string NavMeshCenterY { get; set; } = string.Empty;
    public string NavMeshCenterZ { get; set; } = string.Empty;
    public string NavMeshExtentX { get; set; } = string.Empty;
    public string NavMeshExtentY { get; set; } = string.Empty;
    public string NavMeshExtentZ { get; set; } = string.Empty;
    public string NavMeshArea { get; set; } = string.Empty;
    public string NavMeshSource { get; set; } = string.Empty;
    public bool NavMeshEnabled { get; set; }
    public bool HasBehaviorTreeAgent { get; set; }
    public bool BehaviorTreeEnabled { get; set; }
    public string BehaviorTreeTickInterval { get; set; } = string.Empty;
    public string BehaviorTreeBlackboard { get; set; } = string.Empty;
    public bool HasWheeledVehicle { get; set; }
    public string VehicleChassis { get; set; } = string.Empty;
    public string VehicleUpX { get; set; } = string.Empty;
    public string VehicleUpY { get; set; } = string.Empty;
    public string VehicleUpZ { get; set; } = string.Empty;
    public string VehicleForwardX { get; set; } = string.Empty;
    public string VehicleForwardY { get; set; } = string.Empty;
    public string VehicleForwardZ { get; set; } = string.Empty;
    public string VehicleMaxPitch { get; set; } = string.Empty;
    public string VehicleMaxTorque { get; set; } = string.Empty;
    public string VehicleEngineIdle { get; set; } = string.Empty;
    public string VehicleEngineMax { get; set; } = string.Empty;
    public string VehicleDiffSplit { get; set; } = string.Empty;
    public string VehicleArbStiffness { get; set; } = string.Empty;
    public string VehicleTorqueCurve { get; set; } = string.Empty;
    public string VehicleWheels { get; set; } = string.Empty;
    public bool HasRagdoll { get; set; }
    public bool RagdollActive { get; set; }
    public bool RagdollUseGravity { get; set; }
    public string RagdollLayer { get; set; } = string.Empty;
    public string RagdollMask { get; set; } = string.Empty;
    public string RagdollBonesText { get; set; } = string.Empty;
    public List<EditorRagdollBone> RagdollBonesList { get; set; } = [];
    public bool HasVfxEmitter { get; set; }
    public string VfxEffectName { get; set; } = string.Empty;
    public string VfxAssetPath { get; set; } = string.Empty;
    public string VfxEmissionRate { get; set; } = string.Empty;
    public string VfxLifetime { get; set; } = string.Empty;
    public string VfxStartSpeed { get; set; } = string.Empty;
    public string VfxGravityX { get; set; } = string.Empty;
    public string VfxGravityY { get; set; } = string.Empty;
    public string VfxGravityZ { get; set; } = string.Empty;
    public string VfxSize { get; set; } = string.Empty;
    public string VfxDuration { get; set; } = string.Empty;
    public bool VfxLooping { get; set; }
    public string VfxMaxParticles { get; set; } = string.Empty;
    public string VfxSeed { get; set; } = string.Empty;
    public string VfxColorR { get; set; } = string.Empty;
    public string VfxColorG { get; set; } = string.Empty;
    public string VfxColorB { get; set; } = string.Empty;
    public string VfxColorA { get; set; } = string.Empty;
    public string VfxColorStartR { get; set; } = string.Empty;
    public string VfxColorStartG { get; set; } = string.Empty;
    public string VfxColorStartB { get; set; } = string.Empty;
    public string VfxColorStartA { get; set; } = string.Empty;
    public string VfxColorEndR { get; set; } = string.Empty;
    public string VfxColorEndG { get; set; } = string.Empty;
    public string VfxColorEndB { get; set; } = string.Empty;
    public string VfxColorEndA { get; set; } = string.Empty;
    public string VfxSizeStart { get; set; } = string.Empty;
    public string VfxSizeEnd { get; set; } = string.Empty;
    public string VfxAlphaStart { get; set; } = string.Empty;
    public string VfxAlphaEnd { get; set; } = string.Empty;
    public string VfxEmissionStart { get; set; } = string.Empty;
    public string VfxEmissionEnd { get; set; } = string.Empty;
    public bool VfxSoftParticles { get; set; }
    public string VfxSoftDistance { get; set; } = string.Empty;
    public bool VfxUnlit { get; set; }
    public bool VfxPlaying { get; set; }
    public bool VfxPlayOnAwake { get; set; }
    public string VfxPlayRate { get; set; } = string.Empty;
    public bool VfxGpuEffectDesc { get; set; }
    public string VfxSortingLayer { get; set; } = string.Empty;
    public string VfxSortingOrder { get; set; } = string.Empty;
    public string VfxRendererPriority { get; set; } = string.Empty;
    public bool HasRigidBody2D { get; set; }
    public string RigidBody2DMotionType { get; set; } = string.Empty;
    public string RigidBody2DMass { get; set; } = string.Empty;
    public string RigidBody2DGravityScale { get; set; } = string.Empty;
    public string RigidBody2DLinearDamping { get; set; } = string.Empty;
    public string RigidBody2DAngularDamping { get; set; } = string.Empty;
    public bool RigidBody2DFixedRotation { get; set; }
    public bool RigidBody2DContinuous { get; set; }
    public bool RigidBody2DEnabled { get; set; }
    public bool HasCollider2D { get; set; }
    public string Collider2DShape { get; set; } = string.Empty;
    public string Collider2DSizeX { get; set; } = string.Empty;
    public string Collider2DSizeY { get; set; } = string.Empty;
    public string Collider2DRadius { get; set; } = string.Empty;
    public string Collider2DOffsetX { get; set; } = string.Empty;
    public string Collider2DOffsetY { get; set; } = string.Empty;
    public string Collider2DPoints { get; set; } = string.Empty;
    public bool Collider2DTrigger { get; set; }
    public bool Collider2DEnabled { get; set; }
    public string Collider2DFriction { get; set; } = string.Empty;
    public string Collider2DRestitution { get; set; } = string.Empty;
    public string Collider2DLayer { get; set; } = string.Empty;
    public string Collider2DMask { get; set; } = string.Empty;
    public bool HasJoint2D { get; set; }
    public string Joint2DConnected { get; set; } = string.Empty;
    public string Joint2DKind { get; set; } = string.Empty;
    public string Joint2DAnchorAX { get; set; } = string.Empty;
    public string Joint2DAnchorAY { get; set; } = string.Empty;
    public string Joint2DAnchorBX { get; set; } = string.Empty;
    public string Joint2DAnchorBY { get; set; } = string.Empty;
    public string Joint2DAxisX { get; set; } = string.Empty;
    public string Joint2DAxisY { get; set; } = string.Empty;
    public string Joint2DLength { get; set; } = string.Empty;
    public bool Joint2DEnableLimit { get; set; }
    public string Joint2DMinLimit { get; set; } = string.Empty;
    public string Joint2DMaxLimit { get; set; } = string.Empty;
    public bool Joint2DEnableMotor { get; set; }
    public string Joint2DMotorSpeed { get; set; } = string.Empty;
    public string Joint2DMaxMotorForce { get; set; } = string.Empty;
    public string Joint2DFrequency { get; set; } = string.Empty;
    public string Joint2DDamping { get; set; } = string.Empty;
    public bool Joint2DCollideConnected { get; set; }
    public bool Joint2DEnabled { get; set; }
    public List<string> AttachedComponents { get; set; } = [];
    public List<string> AddComponentTypes { get; set; } = [];
    public List<EditorEntity> Entities { get; set; } = [];
}

public sealed class EditorEntity
{
    public ulong Id { get; set; }
    public string Name { get; set; } = string.Empty;
    public int Depth { get; set; }
    public bool Selected { get; set; }
    public bool Disabled { get; set; }
}

public sealed class EditorRagdollBone
{
    public ulong Entity { get; set; }
    public ulong Parent { get; set; }
    public string AnchorX { get; set; } = string.Empty;
    public string AnchorY { get; set; } = string.Empty;
    public string AnchorZ { get; set; } = string.Empty;
    public string Radius { get; set; } = string.Empty;
    public string HalfHeight { get; set; } = string.Empty;
    public string Mass { get; set; } = string.Empty;
}

public sealed class EditorPanel
{
    public string Title { get; set; } = "C# Tools";
    public List<UiSection> Sections { get; set; } = [];
}

public sealed class UiSection
{
    public string Title { get; set; } = string.Empty;
    public List<UiRow> Rows { get; set; } = [];
}

public sealed class UiRow
{
    public string Kind { get; set; } = "text";
    public string? Text { get; set; }
    public string? Id { get; set; }
    public string? Label { get; set; }
    public int Depth { get; set; }
    public bool Selected { get; set; }
    public string? Value { get; set; }
    public bool Checked { get; set; }
    public string? IdX { get; set; }
    public string? IdY { get; set; }
    public string? IdZ { get; set; }
    public string? X { get; set; }
    public string? Y { get; set; }
    public string? Z { get; set; }
    public string? AssetType { get; set; }
    public List<string>? Options { get; set; }
}

public static class EditorUi
{
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        PropertyNameCaseInsensitive = true,
        DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull,
    };

    public static string BuildModel(string contextJson)
    {
        EditorContext context =
            JsonSerializer.Deserialize<EditorContext>(contextJson, JsonOptions) ?? new EditorContext();
        return JsonSerializer.Serialize(BuildPanel(context), JsonOptions);
    }

    [UnmanagedCallersOnly]
    public static int Build(IntPtr contextUtf8, IntPtr outputUtf8, int outputCapacity)
    {
        try
        {
            string contextJson = contextUtf8 == IntPtr.Zero
                ? "{}"
                : Marshal.PtrToStringUTF8(contextUtf8) ?? "{}";
            byte[] bytes = System.Text.Encoding.UTF8.GetBytes(BuildModel(contextJson));
            if (outputUtf8 != IntPtr.Zero && outputCapacity > 0)
            {
                Marshal.Copy(bytes, 0, outputUtf8, Math.Min(bytes.Length, outputCapacity));
            }
            return bytes.Length;
        }
        catch
        {
            return -1;
        }
    }

    private static EditorPanel BuildPanel(EditorContext context)
    {
        EditorPanel panel = new() { Title = "C# Tools" };
        panel.Sections.Add(new UiSection
        {
            Title = "Selection",
            Rows =
            [
                new UiRow
                {
                    Kind = "text",
                    Text = string.IsNullOrEmpty(context.SelectedName)
                        ? "(no selection)"
                        : context.SelectedName,
                },
                new UiRow
                {
                    Kind = "text",
                    Text = $"id {context.SelectedId}  entities {context.EntityCount}  frame {context.Frame}",
                },
            ],
        });
        panel.Sections.Add(new UiSection
        {
            Title = "Actions",
            Rows =
            [
                new UiRow { Kind = "button", Id = "focus-selected", Label = "Focus selected" },
                new UiRow { Kind = "button", Id = "add-entity", Label = "Add entity" },
                new UiRow { Kind = "button", Id = "duplicate-entity", Label = "Duplicate" },
            ],
        });
        panel.Sections.Add(new UiSection
        {
            Title = "Entity",
            Rows =
            [
                new UiRow
                {
                    Kind = "input",
                    Id = "entity-name",
                    Label = "Name",
                    Value = context.SelectedName,
                },
                new UiRow
                {
                    Kind = "checkbox",
                    Id = "entity-disabled",
                    Label = "Disabled",
                    Checked = context.SelectedDisabled,
                },
                new UiRow { Kind = "button", Id = "apply-entity-csharp", Label = "Apply entity changes" },
            ],
        });
        if (context.HasTransform)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Transform",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Position",
                        IdX = "csharp-position-x",
                        IdY = "csharp-position-y",
                        IdZ = "csharp-position-z",
                        X = context.PositionX,
                        Y = context.PositionY,
                        Z = context.PositionZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Rotation",
                        IdX = "csharp-rotation-x",
                        IdY = "csharp-rotation-y",
                        IdZ = "csharp-rotation-z",
                        X = context.RotationX,
                        Y = context.RotationY,
                        Z = context.RotationZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Scale",
                        IdX = "csharp-scale-x",
                        IdY = "csharp-scale-y",
                        IdZ = "csharp-scale-z",
                        X = context.ScaleX,
                        Y = context.ScaleY,
                        Z = context.ScaleZ,
                    },
                    new UiRow { Kind = "button", Id = "apply-csharp-transform", Label = "Apply transform" },
                ],
            });
        }
        else
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Transform",
                Rows = [new UiRow { Kind = "text", Text = "No LocalTransform on selected entity" }],
            });
        }
        if (context.HasScript)
        {
            var rows = new List<UiRow>
            {
                new UiRow
                {
                    Kind = "input",
                    Id = "csharp-script-class",
                    Label = "Class",
                    Value = context.ScriptClassName,
                },
                new UiRow
                {
                    Kind = "checkbox",
                    Id = "csharp-script-enabled",
                    Label = "Enabled",
                    Checked = context.ScriptEnabled,
                },
                new UiRow
                {
                    Kind = "button",
                    Id = "apply-csharp-script",
                    Label = "Apply Script",
                },
            };
            if (context.ScriptPropertyNames.Length == 0)
            {
                rows.Add(new UiRow { Kind = "text", Text = "No script properties" });
            }
            else
            {
                for (int index = 0; index < context.ScriptPropertyNames.Length; index++)
                {
                    string type = index < context.ScriptPropertyTypes.Length
                        ? context.ScriptPropertyTypes[index]
                        : string.Empty;
                    string value = index < context.ScriptPropertyValues.Length
                        ? context.ScriptPropertyValues[index]
                        : string.Empty;
                    rows.Add(new UiRow
                    {
                        Kind = "input",
                        Id = $"csharp-script-prop-{index}",
                        Label = $"{context.ScriptPropertyNames[index]} [{type}]",
                        Value = value,
                    });
                }
                rows.Add(new UiRow
                {
                    Kind = "button",
                    Id = "apply-csharp-script-properties",
                    Label = "Apply Script Properties",
                });
            }
            rows.Add(new UiRow
            {
                Kind = "input",
                Id = "csharp-script-new-property",
                Label = "New property",
            });
            rows.Add(new UiRow
            {
                Kind = "select",
                Id = "csharp-script-new-property-type",
                Label = "Property type",
                Value = "bool",
                Options = ["bool", "int", "float", "string", "vec2", "vec3", "vec4", "guid"],
            });
            rows.Add(new UiRow
            {
                Kind = "button",
                Id = "csharp-script-add-property",
                Label = "Add property",
            });
            rows.Add(new UiRow
            {
                Kind = "button",
                Id = "csharp-script-remove-property",
                Label = "Remove property",
            });
            panel.Sections.Add(new UiSection
            {
                Title = "Script",
                Rows = rows,
            });
        }
        if (context.HasMeshRenderer)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "MeshRenderer",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "asset",
                        Id = "csharp-mesh-guid",
                        Label = "Mesh",
                        Value = context.MeshGuid,
                        AssetType = "MeshAsset",
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-mesh-materials",
                        Label = "Materials",
                        Value = context.MeshMaterials,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "csharp-mesh-material-from-asset",
                        Label = "Append selected MaterialAsset",
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-mesh-submesh-materials",
                        Label = "Submesh slots",
                        Value = context.MeshSubmeshMaterials,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-mesh-cast-shadows",
                        Label = "Cast shadows",
                        Checked = context.MeshCastShadows,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-mesh-receive-shadows",
                        Label = "Receive shadows",
                        Checked = context.MeshReceiveShadows,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-mesh-sorting-layer",
                        Label = "Sorting layer",
                        Value = context.MeshSortingLayer,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-mesh-sorting-order",
                        Label = "Sorting order",
                        Value = context.MeshSortingOrder,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-mesh-light-layer",
                        Label = "Light layer",
                        Value = context.MeshLightLayer,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-mesh-renderer",
                        Label = "Apply MeshRenderer",
                    },
                ],
            });
        }
        if (context.HasSpriteRenderer)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "SpriteRenderer",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "asset",
                        Id = "csharp-sprite-guid",
                        Label = "Sprite",
                        Value = context.SpriteGuid,
                        AssetType = "SpriteAsset",
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Color",
                        IdX = "csharp-sprite-color-r",
                        IdY = "csharp-sprite-color-g",
                        IdZ = "csharp-sprite-color-b",
                        X = context.SpriteColorR,
                        Y = context.SpriteColorG,
                        Z = context.SpriteColorB,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-sprite-color-a",
                        Label = "Alpha",
                        Value = context.SpriteColorA,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-sprite-flip-x",
                        Label = "Flip X",
                        Checked = context.SpriteFlipX,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-sprite-flip-y",
                        Label = "Flip Y",
                        Checked = context.SpriteFlipY,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-sprite-alpha-clip",
                        Label = "Alpha clip",
                        Checked = context.SpriteAlphaClip,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-sprite-alpha-cutoff",
                        Label = "Alpha cutoff",
                        Value = context.SpriteAlphaCutoff,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-sprite-mask-interaction",
                        Label = "Mask interaction",
                        Value = context.SpriteMaskInteraction,
                        Options = ["None", "Inside", "Outside"],
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-sprite-sorting-layer",
                        Label = "Sorting layer",
                        Value = context.SpriteSortingLayer,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-sprite-sorting-order",
                        Label = "Sorting order",
                        Value = context.SpriteSortingOrder,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-sprite-renderer-priority",
                        Label = "Priority",
                        Value = context.SpriteRendererPriority,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-sprite-light-layer",
                        Label = "Light layer",
                        Value = context.SpriteLightLayer,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-sprite-cast-shadows",
                        Label = "Cast shadows",
                        Checked = context.SpriteCastShadows,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-sprite-receive-shadows",
                        Label = "Receive shadows",
                        Checked = context.SpriteReceiveShadows,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-sprite-size-x",
                        Label = "Size X",
                        Value = context.SpriteSizeX,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-sprite-size-y",
                        Label = "Size Y",
                        Value = context.SpriteSizeY,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-sprite-draw-mode",
                        Label = "Draw mode",
                        Value = context.SpriteDrawMode,
                        Options = ["Simple", "Sliced", "Tiled"],
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-sprite-tile-mode",
                        Label = "Tile mode",
                        Value = context.SpriteTileMode,
                        Options = ["Continuous", "Adaptive"],
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-sprite-sort-point",
                        Label = "Sort point",
                        Value = context.SpriteSortPoint,
                        Options = ["Center", "Pivot"],
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-sprite-renderer",
                        Label = "Apply SpriteRenderer",
                    },
                ],
            });
        }
        if (context.HasSpriteMask)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "SpriteMask",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "asset",
                        Id = "csharp-sprite-mask-sprite",
                        Label = "Sprite",
                        Value = context.SpriteMaskGuid,
                        AssetType = "SpriteAsset",
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-sprite-mask-cutoff",
                        Label = "Alpha cutoff",
                        Value = context.SpriteMaskAlphaCutoff,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-sprite-mask-front",
                        Label = "Front range",
                        Value = context.SpriteMaskFrontRange,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-sprite-mask-back",
                        Label = "Back range",
                        Value = context.SpriteMaskBackRange,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-sprite-mask-enabled",
                        Label = "Enabled",
                        Checked = context.SpriteMaskEnabled,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-sprite-mask",
                        Label = "Apply SpriteMask",
                    },
                ],
            });
        }
        if (context.HasCamera)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Camera",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-camera-projection",
                        Label = "Projection",
                        Value = context.CameraProjection,
                        Options = ["Perspective", "Orthographic"],
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-camera-yfov",
                        Label = "Y FOV",
                        Value = context.CameraYfov,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-camera-near",
                        Label = "Near",
                        Value = context.CameraNear,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-camera-far",
                        Label = "Far",
                        Value = context.CameraFar,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-camera-xmag",
                        Label = "X mag",
                        Value = context.CameraXmag,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-camera-ymag",
                        Label = "Y mag",
                        Value = context.CameraYmag,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-camera-priority",
                        Label = "Priority",
                        Value = context.CameraPriority,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-camera-culling-mask",
                        Label = "Culling mask",
                        Value = context.CameraCullingMask,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Clear color",
                        IdX = "csharp-camera-clear-r",
                        IdY = "csharp-camera-clear-g",
                        IdZ = "csharp-camera-clear-b",
                        X = context.CameraClearR,
                        Y = context.CameraClearG,
                        Z = context.CameraClearB,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-camera-clear-a",
                        Label = "Clear alpha",
                        Value = context.CameraClearA,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-camera",
                        Label = "Apply Camera",
                    },
                ],
            });
        }
        if (context.HasLight)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Light",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-light-type",
                        Label = "Type",
                        Value = context.LightType,
                        Options = ["Directional", "Point", "Spot", "Area"],
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Color",
                        IdX = "csharp-light-color-r",
                        IdY = "csharp-light-color-g",
                        IdZ = "csharp-light-color-b",
                        X = context.LightColorR,
                        Y = context.LightColorG,
                        Z = context.LightColorB,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-light-intensity",
                        Label = "Intensity",
                        Value = context.LightIntensity,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-light-range",
                        Label = "Range",
                        Value = context.LightRange,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-light-inner-cone",
                        Label = "Inner cone",
                        Value = context.LightInnerCone,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-light-outer-cone",
                        Label = "Outer cone",
                        Value = context.LightOuterCone,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-light-cast-shadows",
                        Label = "Cast shadows",
                        Checked = context.LightCastShadows,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-light-layer-mask",
                        Label = "Layer mask",
                        Value = context.LightLayerMask,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-light",
                        Label = "Apply Light",
                    },
                ],
            });
        }
        if (context.HasAudioSource)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "AudioSource",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "asset",
                        Id = "csharp-audio-clip",
                        Label = "Clip",
                        Value = context.AudioClip,
                        AssetType = "RawFileAsset",
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-audio-bus",
                        Label = "Bus",
                        Value = context.AudioBus,
                        Options = ["Master", "Music", "Sfx", "Voice"],
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-audio-priority",
                        Label = "Priority",
                        Value = context.AudioPriority,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-audio-volume",
                        Label = "Volume",
                        Value = context.AudioVolume,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-audio-pitch",
                        Label = "Pitch",
                        Value = context.AudioPitch,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-audio-loop",
                        Label = "Loop",
                        Checked = context.AudioLoop,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-audio-play-on-awake",
                        Label = "Play on awake",
                        Checked = context.AudioPlayOnAwake,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-audio-spatial",
                        Label = "Spatial",
                        Checked = context.AudioSpatial,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-audio-min-distance",
                        Label = "Min distance",
                        Value = context.AudioMinDistance,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-audio-max-distance",
                        Label = "Max distance",
                        Value = context.AudioMaxDistance,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-audio-rolloff",
                        Label = "Rolloff",
                        Value = context.AudioRolloff,
                        Options = ["Logarithmic", "Linear"],
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-audio-source",
                        Label = "Apply AudioSource",
                    },
                ],
            });
        }
        if (context.HasAudioListener)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "AudioListener",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-listener-enabled",
                        Label = "Enabled",
                        Checked = context.AudioListenerEnabled,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-audio-listener",
                        Label = "Apply AudioListener",
                    },
                ],
            });
        }
        if (context.HasAudioReverbZone)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "AudioReverbZone",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-reverb-enabled",
                        Label = "Enabled",
                        Checked = context.AudioReverbEnabled,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-reverb-preset",
                        Label = "Preset",
                        Value = context.AudioReverbPreset,
                        Options = ["Off", "Generic", "Room", "Hall", "Cave", "Outdoor"],
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-reverb-priority",
                        Label = "Priority",
                        Value = context.AudioReverbPriority,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-reverb-transition",
                        Label = "Transition",
                        Value = context.AudioReverbTransition,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Half extents",
                        IdX = "csharp-reverb-extent-x",
                        IdY = "csharp-reverb-extent-y",
                        IdZ = "csharp-reverb-extent-z",
                        X = context.AudioReverbExtentX,
                        Y = context.AudioReverbExtentY,
                        Z = context.AudioReverbExtentZ,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-audio-reverb",
                        Label = "Apply AudioReverbZone",
                    },
                ],
            });
        }
        if (context.HasVideoPlayer)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "VideoPlayer",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-video-asset-path",
                        Label = "Asset path",
                        Value = context.VideoAssetPath,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-video-subtitle-path",
                        Label = "Subtitle path",
                        Value = context.VideoSubtitlePath,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-video-clip",
                        Label = "Clip GUID",
                        Value = context.VideoClip,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-video-awake",
                        Label = "Play on awake",
                        Checked = context.VideoPlayOnAwake,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-video-paused",
                        Label = "Paused",
                        Checked = context.VideoPaused,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-video-loop",
                        Label = "Loop",
                        Checked = context.VideoLoop,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-video-muted",
                        Label = "Muted",
                        Checked = context.VideoMuted,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-video-mute-embedded",
                        Label = "Mute embedded audio",
                        Checked = context.VideoMuteEmbeddedAudio,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-video-subtitles",
                        Label = "Subtitles",
                        Checked = context.VideoSubtitlesEnabled,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-video-volume",
                        Label = "Volume",
                        Value = context.VideoVolume,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-video-speed",
                        Label = "Playback speed",
                        Value = context.VideoPlaybackSpeed,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-video-render-mode",
                        Label = "Render mode",
                        Value = context.VideoRenderMode,
                        Options = ["Fullscreen", "Surface"],
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-video-aspect-mode",
                        Label = "Aspect mode",
                        Value = context.VideoAspectMode,
                        Options = ["Fit", "Cover", "Stretch"],
                    },
                    new UiRow
                    {
                        Kind = "vec2",
                        Label = "Surface size",
                        IdX = "csharp-video-surface-x",
                        IdY = "csharp-video-surface-y",
                        X = context.VideoSurfaceX,
                        Y = context.VideoSurfaceY,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-video-double-sided",
                        Label = "Double sided",
                        Checked = context.VideoDoubleSided,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-video-post-process",
                        Label = "Receive scene post process",
                        Checked = context.VideoReceiveScenePostProcess,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-video-sort-layer",
                        Label = "Sorting layer",
                        Value = context.VideoSortingLayer,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-video-sort-order",
                        Label = "Sorting order",
                        Value = context.VideoSortingOrder,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-video-render-priority",
                        Label = "Renderer priority",
                        Value = context.VideoRendererPriority,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-video-player",
                        Label = "Apply VideoPlayer",
                    },
                ],
            });
        }
        if (context.HasDecal)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Decal",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-decal-enabled",
                        Label = "Enabled",
                        Checked = context.DecalEnabled,
                    },
                    new UiRow
                    {
                        Kind = "asset",
                        Id = "csharp-decal-albedo",
                        Label = "Albedo",
                        Value = context.DecalAlbedo,
                        AssetType = "TextureAsset",
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Position",
                        IdX = "csharp-decal-position-x",
                        IdY = "csharp-decal-position-y",
                        IdZ = "csharp-decal-position-z",
                        X = context.DecalPositionX,
                        Y = context.DecalPositionY,
                        Z = context.DecalPositionZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Rotation",
                        IdX = "csharp-decal-rotation-x",
                        IdY = "csharp-decal-rotation-y",
                        IdZ = "csharp-decal-rotation-z",
                        X = context.DecalRotationX,
                        Y = context.DecalRotationY,
                        Z = context.DecalRotationZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Size",
                        IdX = "csharp-decal-size-x",
                        IdY = "csharp-decal-size-y",
                        IdZ = "csharp-decal-size-z",
                        X = context.DecalSizeX,
                        Y = context.DecalSizeY,
                        Z = context.DecalSizeZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Color",
                        IdX = "csharp-decal-color-r",
                        IdY = "csharp-decal-color-g",
                        IdZ = "csharp-decal-color-b",
                        X = context.DecalColorR,
                        Y = context.DecalColorG,
                        Z = context.DecalColorB,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-decal-color-a",
                        Label = "Alpha",
                        Value = context.DecalColorA,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-decal-opacity",
                        Label = "Opacity",
                        Value = context.DecalOpacity,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-decal-layer-mask",
                        Label = "Layer mask",
                        Value = context.DecalLayerMask,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-decal-channel-mask",
                        Label = "Channel mask",
                        Value = context.DecalChannelMask,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-decal",
                        Label = "Apply Decal",
                    },
                ],
            });
        }
        if (context.HasReflectionProbe)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "ReflectionProbe",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-probe-enabled",
                        Label = "Enabled",
                        Checked = context.ReflectionProbeEnabled,
                    },
                    new UiRow
                    {
                        Kind = "asset",
                        Id = "csharp-probe-image",
                        Label = "Image",
                        Value = context.ReflectionProbeImage,
                        AssetType = "TextureAsset",
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Position",
                        IdX = "csharp-probe-position-x",
                        IdY = "csharp-probe-position-y",
                        IdZ = "csharp-probe-position-z",
                        X = context.ReflectionProbePositionX,
                        Y = context.ReflectionProbePositionY,
                        Z = context.ReflectionProbePositionZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Rotation",
                        IdX = "csharp-probe-rotation-x",
                        IdY = "csharp-probe-rotation-y",
                        IdZ = "csharp-probe-rotation-z",
                        X = context.ReflectionProbeRotationX,
                        Y = context.ReflectionProbeRotationY,
                        Z = context.ReflectionProbeRotationZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Box extents",
                        IdX = "csharp-probe-extent-x",
                        IdY = "csharp-probe-extent-y",
                        IdZ = "csharp-probe-extent-z",
                        X = context.ReflectionProbeExtentX,
                        Y = context.ReflectionProbeExtentY,
                        Z = context.ReflectionProbeExtentZ,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-probe-blend",
                        Label = "Blend distance",
                        Value = context.ReflectionProbeBlendDistance,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-probe-intensity",
                        Label = "Intensity",
                        Value = context.ReflectionProbeIntensity,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-reflection-probe",
                        Label = "Apply ReflectionProbe",
                    },
                ],
            });
        }
        if (context.HasLocalFog)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "LocalFog",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-fog-enabled",
                        Label = "Enabled",
                        Checked = context.LocalFogEnabled,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-fog-shape",
                        Label = "Shape",
                        Value = context.LocalFogShape,
                        Options = ["Box", "Sphere"],
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-fog-falloff",
                        Label = "Falloff",
                        Value = context.LocalFogFalloff,
                        Options = ["Linear", "Exponential"],
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Center",
                        IdX = "csharp-fog-center-x",
                        IdY = "csharp-fog-center-y",
                        IdZ = "csharp-fog-center-z",
                        X = context.LocalFogCenterX,
                        Y = context.LocalFogCenterY,
                        Z = context.LocalFogCenterZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Rotation",
                        IdX = "csharp-fog-rotation-x",
                        IdY = "csharp-fog-rotation-y",
                        IdZ = "csharp-fog-rotation-z",
                        X = context.LocalFogRotationX,
                        Y = context.LocalFogRotationY,
                        Z = context.LocalFogRotationZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Size",
                        IdX = "csharp-fog-size-x",
                        IdY = "csharp-fog-size-y",
                        IdZ = "csharp-fog-size-z",
                        X = context.LocalFogSizeX,
                        Y = context.LocalFogSizeY,
                        Z = context.LocalFogSizeZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Albedo",
                        IdX = "csharp-fog-albedo-r",
                        IdY = "csharp-fog-albedo-g",
                        IdZ = "csharp-fog-albedo-b",
                        X = context.LocalFogAlbedoR,
                        Y = context.LocalFogAlbedoG,
                        Z = context.LocalFogAlbedoB,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-fog-mean-free-path",
                        Label = "Mean free path",
                        Value = context.LocalFogMeanFreePath,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-fog-anisotropy",
                        Label = "Anisotropy",
                        Value = context.LocalFogAnisotropy,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-fog-fade-start",
                        Label = "Fade start",
                        Value = context.LocalFogFadeStart,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-fog-fade-end",
                        Label = "Fade end",
                        Value = context.LocalFogFadeEnd,
                    },
                    new UiRow
                    {
                        Kind = "asset",
                        Id = "csharp-fog-mask",
                        Label = "Mask",
                        Value = context.LocalFogMask,
                        AssetType = "TextureAsset",
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-fog-mask-intensity",
                        Label = "Mask intensity",
                        Value = context.LocalFogMaskIntensity,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-local-fog",
                        Label = "Apply LocalFog",
                    },
                ],
            });
        }
        if (context.HasMorph)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Morph",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "text",
                        Text = context.MorphTargets,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-morph-weights",
                        Label = "Weights",
                        Value = context.MorphWeights,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-morph",
                        Label = "Apply Morph",
                    },
                ],
            });
        }
        if (context.HasAnimation)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Animation",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "text",
                        Text = context.AnimationClipCount,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-animation-playing",
                        Label = "Playing",
                        Checked = context.AnimationPlaying,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-animation-root-motion",
                        Label = "Root motion",
                        Checked = context.AnimationRootMotion,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-animation-clip-index",
                        Label = "Clip index",
                        Value = context.AnimationClipIndex,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-animation-speed",
                        Label = "Speed",
                        Value = context.AnimationSpeed,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-animation-time",
                        Label = "Time",
                        Value = context.AnimationTime,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-animation-fade-duration",
                        Label = "Fade duration",
                        Value = context.AnimationFadeDuration,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-animation-fade-mode",
                        Label = "Fade mode",
                        Value = context.AnimationFadeMode,
                        Options =
                        [
                            "Fixed Speed",
                            "Fixed Duration",
                            "From Start",
                            "Normalized Speed",
                            "Normalized Duration",
                            "Normalized From Start",
                        ],
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-animation-sequence-mode",
                        Label = "Sequence mode",
                        Value = context.AnimationSequenceMode,
                        Options = ["Single", "Once", "Loop"],
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-animation",
                        Label = "Apply Animation",
                    },
                ],
            });
        }
        if (context.HasAnimationBlendTree)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Animation BlendTree",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-blend-tree-enabled",
                        Label = "Enabled",
                        Checked = context.BlendTreeEnabled,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-blend-tree-sync",
                        Label = "Synchronize phase",
                        Checked = context.BlendTreeSynchronizePhase,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-blend-tree-mode",
                        Label = "Mode",
                        Value = context.BlendTreeMode,
                        Options = ["Linear 1D", "Directional 2D", "Cartesian 2D"],
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-blend-tree-param-x",
                        Label = "Parameter X",
                        Value = context.BlendTreeParameterX,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-blend-tree-param-y",
                        Label = "Parameter Y",
                        Value = context.BlendTreeParameterY,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-blend-tree-samples",
                        Label = "Samples (clip x y ; ...)",
                        Value = context.BlendTreeSamples,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-blend-tree",
                        Label = "Apply AnimationBlendTree",
                    },
                ],
            });
        }
        if (context.HasAnimationIK)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Animation IK",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "hidden",
                        Id = "csharp-ik-rig-present",
                        Value = context.HasAnimationRig ? "true" : "false",
                    },
                    new UiRow
                    {
                        Kind = "hidden",
                        Id = "csharp-ik-foot-present",
                        Value = context.HasAnimationFootIK ? "true" : "false",
                    },
                    new UiRow
                    {
                        Kind = "hidden",
                        Id = "csharp-ik-hand-present",
                        Value = context.HasAnimationHandIK ? "true" : "false",
                    },
                    new UiRow
                    {
                        Kind = "hidden",
                        Id = "csharp-ik-lookat-present",
                        Value = context.HasAnimationLookAtIK ? "true" : "false",
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-rig-bones",
                        Label = "Rig bones (role:bone ; ...)",
                        Value = context.AnimationIKRigBones,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-ik-foot-enabled",
                        Label = "Foot enabled",
                        Checked = context.AnimationIKFootEnabled,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-ik-foot-ground",
                        Label = "Foot ground query",
                        Checked = context.AnimationIKFootUseGroundQuery,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-foot-left",
                        Label = "Foot left target",
                        Value = context.AnimationIKFootLeft,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-foot-right",
                        Label = "Foot right target",
                        Value = context.AnimationIKFootRight,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-foot-mask",
                        Label = "Foot ground mask",
                        Value = context.AnimationIKFootMask,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-foot-step",
                        Label = "Foot max step",
                        Value = context.AnimationIKFootStepHeight,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-foot-offset",
                        Label = "Foot offset",
                        Value = context.AnimationIKFootOffset,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-foot-hip",
                        Label = "Foot hip offset",
                        Value = context.AnimationIKFootHipOffset,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-foot-weight",
                        Label = "Foot weight",
                        Value = context.AnimationIKFootWeight,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-ik-hand-enabled",
                        Label = "Hand enabled",
                        Checked = context.AnimationIKHandEnabled,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-hand-left",
                        Label = "Hand left target",
                        Value = context.AnimationIKHandLeft,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-hand-right",
                        Label = "Hand right target",
                        Value = context.AnimationIKHandRight,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-hand-weight",
                        Label = "Hand weight",
                        Value = context.AnimationIKHandWeight,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-ik-lookat-enabled",
                        Label = "LookAt enabled",
                        Checked = context.AnimationIKLookAtEnabled,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-lookat-target",
                        Label = "LookAt target",
                        Value = context.AnimationIKLookAtTarget,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-lookat-body",
                        Label = "LookAt body weight",
                        Value = context.AnimationIKLookAtBodyWeight,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-lookat-head",
                        Label = "LookAt head weight",
                        Value = context.AnimationIKLookAtHeadWeight,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-lookat-eyes",
                        Label = "LookAt eyes weight",
                        Value = context.AnimationIKLookAtEyesWeight,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-lookat-clamp",
                        Label = "LookAt clamp",
                        Value = context.AnimationIKLookAtClampWeight,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-lookat-yaw",
                        Label = "LookAt max yaw",
                        Value = context.AnimationIKLookAtMaxYaw,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-ik-lookat-pitch",
                        Label = "LookAt max pitch",
                        Value = context.AnimationIKLookAtMaxPitch,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-animation-ik",
                        Label = "Apply Animation IK",
                    },
                ],
            });
        }
        if (context.HasAnimationLOD)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Animation LOD",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-lod-enabled",
                        Label = "Enabled",
                        Checked = context.AnimationLODEnabled,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-lod-full",
                        Label = "Full rate distance",
                        Value = context.AnimationLODFullDistance,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-lod-half",
                        Label = "Half rate distance",
                        Value = context.AnimationLODHalfDistance,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-lod-low",
                        Label = "Low rate distance",
                        Value = context.AnimationLODLowDistance,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-lod-cull",
                        Label = "Cull distance",
                        Value = context.AnimationLODCullDistance,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-lod-stride",
                        Label = "Max update stride",
                        Value = context.AnimationLODStride,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-animation-lod",
                        Label = "Apply AnimationLOD",
                    },
                ],
            });
        }
        if (context.HasRigidBody)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "RigidBody",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-rb-motion-type",
                        Label = "Motion type",
                        Value = context.RigidBodyMotionType,
                        Options = ["Static", "Kinematic", "Dynamic"],
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-rb-mass",
                        Label = "Mass",
                        Value = context.RigidBodyMass,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-rb-drag",
                        Label = "Drag",
                        Value = context.RigidBodyDrag,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-rb-angular-drag",
                        Label = "Angular drag",
                        Value = context.RigidBodyAngularDrag,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-rb-gravity",
                        Label = "Use gravity",
                        Checked = context.RigidBodyUseGravity,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-rb-constraints",
                        Label = "Constraints",
                        Value = context.RigidBodyConstraints,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-rb-interpolation",
                        Label = "Interpolation",
                        Value = context.RigidBodyInterpolation,
                        Options = ["None", "Interpolate", "Extrapolate"],
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-rigidbody",
                        Label = "Apply RigidBody",
                    },
                ],
            });
        }
        if (context.HasCollider)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Collider",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-collider-shape",
                        Label = "Shape",
                        Value = context.ColliderShape,
                        Options = ["Box", "Sphere", "Capsule", "Mesh", "ConvexHull"],
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Size",
                        IdX = "csharp-collider-size-x",
                        IdY = "csharp-collider-size-y",
                        IdZ = "csharp-collider-size-z",
                        X = context.ColliderSizeX,
                        Y = context.ColliderSizeY,
                        Z = context.ColliderSizeZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Center",
                        IdX = "csharp-collider-center-x",
                        IdY = "csharp-collider-center-y",
                        IdZ = "csharp-collider-center-z",
                        X = context.ColliderCenterX,
                        Y = context.ColliderCenterY,
                        Z = context.ColliderCenterZ,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-collider-trigger",
                        Label = "Trigger",
                        Checked = context.ColliderTrigger,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-collider-double-sided",
                        Label = "Double sided",
                        Checked = context.ColliderDoubleSided,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-collider-friction",
                        Label = "Friction",
                        Value = context.ColliderFriction,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-collider-restitution",
                        Label = "Restitution",
                        Value = context.ColliderRestitution,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-collider-layer",
                        Label = "Layer",
                        Value = context.ColliderLayer,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-collider-mask",
                        Label = "Mask",
                        Value = context.ColliderMask,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-collider",
                        Label = "Apply Collider",
                    },
                ],
            });
        }
        if (context.HasCompoundCollider)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "CompoundCollider",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-compound-trigger",
                        Label = "Trigger",
                        Checked = context.CompoundTrigger,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-compound-friction",
                        Label = "Friction",
                        Value = context.CompoundFriction,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-compound-restitution",
                        Label = "Restitution",
                        Value = context.CompoundRestitution,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-compound-layer",
                        Label = "Layer",
                        Value = context.CompoundLayer,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-compound-mask",
                        Label = "Mask",
                        Value = context.CompoundMask,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-compound-parts",
                        Label = "Parts (shape cx cy cz rx ry rz sx sy sz ; ...)",
                        Value = context.CompoundParts,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-compound",
                        Label = "Apply CompoundCollider",
                    },
                ],
            });
        }
        if (context.HasJoint)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Joint",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "entity",
                        Id = "csharp-joint-connected",
                        Label = "Connected",
                        Value = context.JointConnected,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-joint-kind",
                        Label = "Kind",
                        Value = context.JointKind,
                        Options = ["Fixed", "Hinge", "Distance"],
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Anchor A",
                        IdX = "csharp-joint-anchor-a-x",
                        IdY = "csharp-joint-anchor-a-y",
                        IdZ = "csharp-joint-anchor-a-z",
                        X = context.JointAnchorAX,
                        Y = context.JointAnchorAY,
                        Z = context.JointAnchorAZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Anchor B",
                        IdX = "csharp-joint-anchor-b-x",
                        IdY = "csharp-joint-anchor-b-y",
                        IdZ = "csharp-joint-anchor-b-z",
                        X = context.JointAnchorBX,
                        Y = context.JointAnchorBY,
                        Z = context.JointAnchorBZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Axis",
                        IdX = "csharp-joint-axis-x",
                        IdY = "csharp-joint-axis-y",
                        IdZ = "csharp-joint-axis-z",
                        X = context.JointAxisX,
                        Y = context.JointAxisY,
                        Z = context.JointAxisZ,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-joint-min-distance",
                        Label = "Min distance",
                        Value = context.JointMinDistance,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-joint-max-distance",
                        Label = "Max distance",
                        Value = context.JointMaxDistance,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-joint-min-angle",
                        Label = "Min angle",
                        Value = context.JointMinAngle,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-joint-max-angle",
                        Label = "Max angle",
                        Value = context.JointMaxAngle,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-joint",
                        Label = "Apply Joint",
                    },
                ],
            });
        }
        if (context.HasCharacterController)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "CharacterController",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-character-radius",
                        Label = "Radius",
                        Value = context.CharacterRadius,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-character-height",
                        Label = "Height",
                        Value = context.CharacterHeight,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-character-mass",
                        Label = "Mass",
                        Value = context.CharacterMass,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-character-max-strength",
                        Label = "Max strength",
                        Value = context.CharacterMaxStrength,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-character-max-slope",
                        Label = "Max slope",
                        Value = context.CharacterMaxSlope,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-character-mask",
                        Label = "Mask",
                        Value = context.CharacterMask,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-character-gravity",
                        Label = "Use gravity",
                        Checked = context.CharacterUseGravity,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-character-controller",
                        Label = "Apply CharacterController",
                    },
                ],
            });
        }
        if (context.HasNavAgent)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "NavAgent",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-nav-agent-type",
                        Label = "Agent type",
                        Value = context.NavAgentType,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-nav-agent-radius",
                        Label = "Radius",
                        Value = context.NavAgentRadius,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-nav-agent-height",
                        Label = "Height",
                        Value = context.NavAgentHeight,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-nav-agent-speed",
                        Label = "Speed",
                        Value = context.NavAgentSpeed,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-nav-agent-stopping",
                        Label = "Stopping distance",
                        Value = context.NavAgentStoppingDistance,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-nav-agent-avoidance",
                        Label = "Avoidance",
                        Value = context.NavAgentAvoidance,
                        Options = ["None", "Steering", "Crowd"],
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-nav-agent-area-mask",
                        Label = "Area mask",
                        Value = context.NavAgentAreaMask,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-nav-agent-enabled",
                        Label = "Enabled",
                        Checked = context.NavAgentEnabled,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-navagent",
                        Label = "Apply NavAgent",
                    },
                ],
            });
        }
        if (context.HasNavMeshVolume)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "NavMeshVolume",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Center",
                        IdX = "csharp-nav-volume-center-x",
                        IdY = "csharp-nav-volume-center-y",
                        IdZ = "csharp-nav-volume-center-z",
                        X = context.NavMeshCenterX,
                        Y = context.NavMeshCenterY,
                        Z = context.NavMeshCenterZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Extents",
                        IdX = "csharp-nav-volume-extent-x",
                        IdY = "csharp-nav-volume-extent-y",
                        IdZ = "csharp-nav-volume-extent-z",
                        X = context.NavMeshExtentX,
                        Y = context.NavMeshExtentY,
                        Z = context.NavMeshExtentZ,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-nav-volume-area",
                        Label = "Area",
                        Value = context.NavMeshArea,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-nav-volume-source",
                        Label = "Source",
                        Value = context.NavMeshSource,
                        Options = ["Render", "Collision", "Both"],
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-nav-volume-enabled",
                        Label = "Enabled",
                        Checked = context.NavMeshEnabled,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-navvolume",
                        Label = "Apply NavMeshVolume",
                    },
                ],
            });
        }
        if (context.HasBehaviorTreeAgent)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "BehaviorTree",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-behavior-tree-enabled",
                        Label = "Enabled",
                        Checked = context.BehaviorTreeEnabled,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-behavior-tree-tick",
                        Label = "Tick interval",
                        Value = context.BehaviorTreeTickInterval,
                    },
                    new UiRow
                    {
                        Kind = "text",
                        Text = "Blackboard: " + context.BehaviorTreeBlackboard,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-behavior-tree",
                        Label = "Apply BehaviorTree",
                    },
                ],
            });
        }
        if (context.HasWheeledVehicle)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "WheeledVehicle",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "entity",
                        Id = "csharp-vehicle-chassis",
                        Label = "Chassis",
                        Value = context.VehicleChassis,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Up",
                        IdX = "csharp-vehicle-up-x",
                        IdY = "csharp-vehicle-up-y",
                        IdZ = "csharp-vehicle-up-z",
                        X = context.VehicleUpX,
                        Y = context.VehicleUpY,
                        Z = context.VehicleUpZ,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Forward",
                        IdX = "csharp-vehicle-forward-x",
                        IdY = "csharp-vehicle-forward-y",
                        IdZ = "csharp-vehicle-forward-z",
                        X = context.VehicleForwardX,
                        Y = context.VehicleForwardY,
                        Z = context.VehicleForwardZ,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vehicle-max-pitch",
                        Label = "Max pitch/roll",
                        Value = context.VehicleMaxPitch,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vehicle-max-torque",
                        Label = "Max torque",
                        Value = context.VehicleMaxTorque,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vehicle-engine-idle",
                        Label = "Engine idle RPM",
                        Value = context.VehicleEngineIdle,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vehicle-engine-max",
                        Label = "Engine max RPM",
                        Value = context.VehicleEngineMax,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vehicle-diff-split",
                        Label = "Differential split",
                        Value = context.VehicleDiffSplit,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vehicle-arb-stiffness",
                        Label = "Anti-roll stiffness",
                        Value = context.VehicleArbStiffness,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vehicle-torque-curve",
                        Label = "Torque curve",
                        Value = context.VehicleTorqueCurve,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vehicle-wheels",
                        Label = "Wheels",
                        Value = context.VehicleWheels,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-wheeled-vehicle",
                        Label = "Apply WheeledVehicle",
                    },
                ],
            });
        }
        if (context.HasRagdoll)
        {
            List<UiRow> ragdollRows =
            [
                new UiRow
                {
                    Kind = "hidden",
                    Id = "csharp-ragdoll-bone-count",
                    Value = context.RagdollBonesList.Count.ToString(),
                },
                new UiRow
                {
                    Kind = "checkbox",
                    Id = "csharp-ragdoll-active",
                    Label = "Active",
                    Checked = context.RagdollActive,
                },
                new UiRow
                {
                    Kind = "checkbox",
                    Id = "csharp-ragdoll-gravity",
                    Label = "Use gravity",
                    Checked = context.RagdollUseGravity,
                },
                new UiRow
                {
                    Kind = "input",
                    Id = "csharp-ragdoll-layer",
                    Label = "Layer",
                    Value = context.RagdollLayer,
                },
                new UiRow
                {
                    Kind = "input",
                    Id = "csharp-ragdoll-mask",
                    Label = "Mask",
                    Value = context.RagdollMask,
                },
            ];
            if (context.RagdollBonesList.Count == 0)
            {
                ragdollRows.Add(new UiRow
                {
                    Kind = "text",
                    Text = "No bones; use Generate from hierarchy",
                });
            }
            for (int index = 0; index < context.RagdollBonesList.Count; ++index)
            {
                EditorRagdollBone bone = context.RagdollBonesList[index];
                string prefix = $"csharp-ragdoll-bone-{index}";
                ragdollRows.Add(new UiRow
                {
                    Kind = "text",
                    Text = $"Bone {index}",
                });
                ragdollRows.Add(new UiRow
                {
                    Kind = "entity",
                    Id = $"{prefix}-entity",
                    Label = "Entity",
                    Value = bone.Entity.ToString(),
                });
                ragdollRows.Add(new UiRow
                {
                    Kind = "entity",
                    Id = $"{prefix}-parent",
                    Label = "Parent",
                    Value = bone.Parent.ToString(),
                });
                ragdollRows.Add(new UiRow
                {
                    Kind = "vec3",
                    Label = "Anchor",
                    IdX = $"{prefix}-anchor-x",
                    IdY = $"{prefix}-anchor-y",
                    IdZ = $"{prefix}-anchor-z",
                    X = bone.AnchorX,
                    Y = bone.AnchorY,
                    Z = bone.AnchorZ,
                });
                ragdollRows.Add(new UiRow
                {
                    Kind = "input",
                    Id = $"{prefix}-radius",
                    Label = "Radius",
                    Value = bone.Radius,
                });
                ragdollRows.Add(new UiRow
                {
                    Kind = "input",
                    Id = $"{prefix}-half-height",
                    Label = "Half height",
                    Value = bone.HalfHeight,
                });
                ragdollRows.Add(new UiRow
                {
                    Kind = "input",
                    Id = $"{prefix}-mass",
                    Label = "Mass",
                    Value = bone.Mass,
                });
            }
            ragdollRows.Add(new UiRow
            {
                Kind = "button",
                Id = "generate-ragdoll",
                Label = "Generate from hierarchy",
            });
            ragdollRows.Add(new UiRow
            {
                Kind = "button",
                Id = "apply-csharp-ragdoll",
                Label = "Apply Ragdoll",
            });
            panel.Sections.Add(new UiSection { Title = "Ragdoll", Rows = ragdollRows });
        }
        if (context.HasVfxEmitter)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "VfxEmitter",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-effect-name",
                        Label = "Effect name",
                        Value = context.VfxEffectName,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-asset-path",
                        Label = "Asset path",
                        Value = context.VfxAssetPath,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "csharp-vfx-from-asset",
                        Label = "Use selected VFX asset",
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-emission-rate",
                        Label = "Emission rate",
                        Value = context.VfxEmissionRate,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-lifetime",
                        Label = "Lifetime",
                        Value = context.VfxLifetime,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-start-speed",
                        Label = "Start speed",
                        Value = context.VfxStartSpeed,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Gravity",
                        IdX = "csharp-vfx-gravity-x",
                        IdY = "csharp-vfx-gravity-y",
                        IdZ = "csharp-vfx-gravity-z",
                        X = context.VfxGravityX,
                        Y = context.VfxGravityY,
                        Z = context.VfxGravityZ,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-size",
                        Label = "Size",
                        Value = context.VfxSize,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-duration",
                        Label = "Duration",
                        Value = context.VfxDuration,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-vfx-looping",
                        Label = "Looping",
                        Checked = context.VfxLooping,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-max-particles",
                        Label = "Max particles",
                        Value = context.VfxMaxParticles,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-seed",
                        Label = "Seed",
                        Value = context.VfxSeed,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-vfx-soft",
                        Label = "Soft particles",
                        Checked = context.VfxSoftParticles,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-soft-distance",
                        Label = "Soft distance",
                        Value = context.VfxSoftDistance,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-vfx-unlit",
                        Label = "Unlit",
                        Checked = context.VfxUnlit,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-vfx-playing",
                        Label = "Playing",
                        Checked = context.VfxPlaying,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-vfx-play-on-awake",
                        Label = "Play on awake",
                        Checked = context.VfxPlayOnAwake,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-play-rate",
                        Label = "Play rate",
                        Value = context.VfxPlayRate,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-vfx-gpu-desc",
                        Label = "GPU effect desc",
                        Checked = context.VfxGpuEffectDesc,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Base color",
                        IdX = "csharp-vfx-color-r",
                        IdY = "csharp-vfx-color-g",
                        IdZ = "csharp-vfx-color-b",
                        X = context.VfxColorR,
                        Y = context.VfxColorG,
                        Z = context.VfxColorB,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-color-a",
                        Label = "Base alpha",
                        Value = context.VfxColorA,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "Start color",
                        IdX = "csharp-vfx-color-start-r",
                        IdY = "csharp-vfx-color-start-g",
                        IdZ = "csharp-vfx-color-start-b",
                        X = context.VfxColorStartR,
                        Y = context.VfxColorStartG,
                        Z = context.VfxColorStartB,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-color-start-a",
                        Label = "Start alpha",
                        Value = context.VfxColorStartA,
                    },
                    new UiRow
                    {
                        Kind = "vec3",
                        Label = "End color",
                        IdX = "csharp-vfx-color-end-r",
                        IdY = "csharp-vfx-color-end-g",
                        IdZ = "csharp-vfx-color-end-b",
                        X = context.VfxColorEndR,
                        Y = context.VfxColorEndG,
                        Z = context.VfxColorEndB,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-color-end-a",
                        Label = "End alpha",
                        Value = context.VfxColorEndA,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-size-start",
                        Label = "Size start",
                        Value = context.VfxSizeStart,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-size-end",
                        Label = "Size end",
                        Value = context.VfxSizeEnd,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-alpha-start",
                        Label = "Alpha start",
                        Value = context.VfxAlphaStart,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-alpha-end",
                        Label = "Alpha end",
                        Value = context.VfxAlphaEnd,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-emission-start",
                        Label = "Emission start",
                        Value = context.VfxEmissionStart,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-emission-end",
                        Label = "Emission end",
                        Value = context.VfxEmissionEnd,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-sorting-layer",
                        Label = "Sorting layer",
                        Value = context.VfxSortingLayer,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-sorting-order",
                        Label = "Sorting order",
                        Value = context.VfxSortingOrder,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-vfx-renderer-priority",
                        Label = "Renderer priority",
                        Value = context.VfxRendererPriority,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-vfx-emitter",
                        Label = "Apply VfxEmitter",
                    },
                ],
            });
        }
        if (context.HasRigidBody2D)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "RigidBody2D",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-rb2-motion-type",
                        Label = "Motion type",
                        Value = context.RigidBody2DMotionType,
                        Options = ["Static", "Kinematic", "Dynamic"],
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-rb2-mass",
                        Label = "Mass",
                        Value = context.RigidBody2DMass,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-rb2-gravity",
                        Label = "Gravity scale",
                        Value = context.RigidBody2DGravityScale,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-rb2-linear-drag",
                        Label = "Linear damping",
                        Value = context.RigidBody2DLinearDamping,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-rb2-angular-drag",
                        Label = "Angular damping",
                        Value = context.RigidBody2DAngularDamping,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-rb2-fixed-rotation",
                        Label = "Fixed rotation",
                        Checked = context.RigidBody2DFixedRotation,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-rb2-continuous",
                        Label = "Continuous",
                        Checked = context.RigidBody2DContinuous,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-rb2-enabled",
                        Label = "Enabled",
                        Checked = context.RigidBody2DEnabled,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-rigidbody2d",
                        Label = "Apply RigidBody2D",
                    },
                ],
            });
        }
        if (context.HasCollider2D)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Collider2D",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-collider2-shape",
                        Label = "Shape",
                        Value = context.Collider2DShape,
                        Options = ["Box", "Circle", "Capsule", "Polygon", "Edge", "Sprite"],
                    },
                    new UiRow
                    {
                        Kind = "vec2",
                        Label = "Size",
                        IdX = "csharp-collider2-size-x",
                        IdY = "csharp-collider2-size-y",
                        X = context.Collider2DSizeX,
                        Y = context.Collider2DSizeY,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-collider2-radius",
                        Label = "Radius",
                        Value = context.Collider2DRadius,
                    },
                    new UiRow
                    {
                        Kind = "vec2",
                        Label = "Offset",
                        IdX = "csharp-collider2-offset-x",
                        IdY = "csharp-collider2-offset-y",
                        X = context.Collider2DOffsetX,
                        Y = context.Collider2DOffsetY,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-collider2-points",
                        Label = "Points",
                        Value = context.Collider2DPoints,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-collider2-trigger",
                        Label = "Trigger",
                        Checked = context.Collider2DTrigger,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-collider2-enabled",
                        Label = "Enabled",
                        Checked = context.Collider2DEnabled,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-collider2-friction",
                        Label = "Friction",
                        Value = context.Collider2DFriction,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-collider2-restitution",
                        Label = "Restitution",
                        Value = context.Collider2DRestitution,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-collider2-layer",
                        Label = "Layer",
                        Value = context.Collider2DLayer,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-collider2-mask",
                        Label = "Mask",
                        Value = context.Collider2DMask,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-collider2d",
                        Label = "Apply Collider2D",
                    },
                ],
            });
        }
        if (context.HasJoint2D)
        {
            panel.Sections.Add(new UiSection
            {
                Title = "Joint2D",
                Rows =
                [
                    new UiRow
                    {
                        Kind = "entity",
                        Id = "csharp-joint2-connected",
                        Label = "Connected",
                        Value = context.Joint2DConnected,
                    },
                    new UiRow
                    {
                        Kind = "select",
                        Id = "csharp-joint2-kind",
                        Label = "Kind",
                        Value = context.Joint2DKind,
                        Options = ["Distance", "Revolute", "Prismatic", "Weld"],
                    },
                    new UiRow
                    {
                        Kind = "vec2",
                        Label = "Anchor A",
                        IdX = "csharp-joint2-anchor-a-x",
                        IdY = "csharp-joint2-anchor-a-y",
                        X = context.Joint2DAnchorAX,
                        Y = context.Joint2DAnchorAY,
                    },
                    new UiRow
                    {
                        Kind = "vec2",
                        Label = "Anchor B",
                        IdX = "csharp-joint2-anchor-b-x",
                        IdY = "csharp-joint2-anchor-b-y",
                        X = context.Joint2DAnchorBX,
                        Y = context.Joint2DAnchorBY,
                    },
                    new UiRow
                    {
                        Kind = "vec2",
                        Label = "Axis",
                        IdX = "csharp-joint2-axis-x",
                        IdY = "csharp-joint2-axis-y",
                        X = context.Joint2DAxisX,
                        Y = context.Joint2DAxisY,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-joint2-length",
                        Label = "Length",
                        Value = context.Joint2DLength,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-joint2-enable-limit",
                        Label = "Enable limit",
                        Checked = context.Joint2DEnableLimit,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-joint2-min-limit",
                        Label = "Min limit",
                        Value = context.Joint2DMinLimit,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-joint2-max-limit",
                        Label = "Max limit",
                        Value = context.Joint2DMaxLimit,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-joint2-enable-motor",
                        Label = "Enable motor",
                        Checked = context.Joint2DEnableMotor,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-joint2-motor-speed",
                        Label = "Motor speed",
                        Value = context.Joint2DMotorSpeed,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-joint2-max-motor-force",
                        Label = "Max motor force",
                        Value = context.Joint2DMaxMotorForce,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-joint2-frequency",
                        Label = "Frequency",
                        Value = context.Joint2DFrequency,
                    },
                    new UiRow
                    {
                        Kind = "input",
                        Id = "csharp-joint2-damping",
                        Label = "Damping",
                        Value = context.Joint2DDamping,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-joint2-collide-connected",
                        Label = "Collide connected",
                        Checked = context.Joint2DCollideConnected,
                    },
                    new UiRow
                    {
                        Kind = "checkbox",
                        Id = "csharp-joint2-enabled",
                        Label = "Enabled",
                        Checked = context.Joint2DEnabled,
                    },
                    new UiRow
                    {
                        Kind = "button",
                        Id = "apply-csharp-joint2d",
                        Label = "Apply Joint2D",
                    },
                ],
            });
        }
        UiSection componentsSection = new() { Title = "Components" };
        if (context.SelectedId == 0)
        {
            componentsSection.Rows.Add(new UiRow
            {
                Kind = "text",
                Text = "Select an entity to edit components",
            });
        }
        else
        {
            string attached = context.AttachedComponents.Count == 0
                ? "(no components)"
                : string.Join(", ", context.AttachedComponents);
            string addComponentDefault = context.AddComponentTypes.Count > 0
                ? (context.AddComponentTypes.Contains("MeshRenderer")
                    ? "MeshRenderer"
                    : context.AddComponentTypes[0])
                : string.Empty;
            componentsSection.Rows.Add(new UiRow { Kind = "text", Text = $"Attached: {attached}" });
            if (context.AttachedComponents.Count > 0)
            {
                componentsSection.Rows.Add(new UiRow
                {
                    Kind = "select",
                    Id = "csharp-remove-component-type",
                    Label = "Remove",
                    Value = context.AttachedComponents[0],
                    Options = context.AttachedComponents,
                });
                componentsSection.Rows.Add(new UiRow
                {
                    Kind = "button",
                    Id = "csharp-remove-component",
                    Label = "Remove component",
                });
            }
            if (context.AddComponentTypes.Count > 0)
            {
                componentsSection.Rows.Add(new UiRow
                {
                    Kind = "select",
                    Id = "csharp-add-component-type",
                    Label = "Add",
                    Value = addComponentDefault,
                    Options = context.AddComponentTypes,
                });
                componentsSection.Rows.Add(new UiRow
                {
                    Kind = "button",
                    Id = "csharp-add-component",
                    Label = "Add component",
                });
            }
        }
        panel.Sections.Add(componentsSection);

        const int maxEntities = 64;
        UiSection sceneSection = new() { Title = "Scene (C#)" };
        if (context.Entities.Count == 0)
        {
            sceneSection.Rows.Add(new UiRow { Kind = "text", Text = "(no entities)" });
        }
        else
        {
            foreach (EditorEntity entity in context.Entities.Take(maxEntities))
            {
                sceneSection.Rows.Add(new UiRow
                {
                    Kind = "selectable",
                    Id = $"hierarchy-{entity.Id}",
                    Label = entity.Disabled ? $"[off] {entity.Name}" : entity.Name,
                    Depth = entity.Depth,
                    Selected = entity.Selected,
                });
            }
            if (context.EntityCount > sceneSection.Rows.Count)
            {
                sceneSection.Rows.Add(new UiRow
                {
                    Kind = "text",
                    Text = $"showing first {sceneSection.Rows.Count} of {context.EntityCount}",
                });
            }
        }
        panel.Sections.Add(sceneSection);
        panel.Sections.Add(new UiSection
        {
            Title = "Status",
            Rows =
            [
                new UiRow
                {
                    Kind = "text",
                    Text = "Declarative panel generated by Hobi.Editor.UI",
                },
            ],
        });
        return panel;
    }
}

