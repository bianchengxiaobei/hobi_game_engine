using System.Text.Json;
using Hobi.Editor.UI;

string context = """
{
  "selectedName": "Contract",
  "selectedId": 1,
  "hasTransform": true,
  "positionX": "0",
  "positionY": "0",
  "positionZ": "0",
  "rotationX": "0",
  "rotationY": "0",
  "rotationZ": "0",
  "scaleX": "1",
  "scaleY": "1",
  "scaleZ": "1",
  "hasScript": true,
  "scriptClassName": "Contract.Script",
  "scriptEnabled": true,
  "scriptPropertyNames": ["Speed"],
  "scriptPropertyTypes": ["float"],
  "scriptPropertyValues": ["1"],
  "hasMeshRenderer": true,
  "hasSpriteRenderer": true,
  "hasSpriteMask": true,
  "hasCamera": true,
  "hasLight": true,
  "hasAudioSource": true,
  "hasAudioListener": true,
  "hasAudioReverbZone": true,
  "hasVideoPlayer": true,
  "hasDecal": true,
  "hasReflectionProbe": true,
  "hasLocalFog": true,
  "hasMorph": true,
  "hasAnimation": true,
  "hasAnimationBlendTree": true,
  "hasAnimationIK": true,
  "hasAnimationLOD": true,
  "animationLODEnabled": true,
  "hasAnimationRig": true,
  "hasAnimationFootIK": true,
  "hasAnimationHandIK": true,
  "hasAnimationLookAtIK": true,
  "hasRigidBody": true,
  "hasCollider": true,
  "hasCompoundCollider": true,
  "hasJoint": true,
  "hasCharacterController": true,
  "hasNavAgent": true,
  "hasNavMeshVolume": true,
  "hasBehaviorTreeAgent": true,
  "hasWheeledVehicle": true,
  "hasRagdoll": true,
  "ragdollBonesList": [],
  "hasVfxEmitter": true,
  "hasRigidBody2D": true,
  "hasCollider2D": true,
  "hasJoint2D": true,
  "attachedComponents": ["Script"],
  "addComponentTypes": ["Camera"],
  "entities": []
}
""";

string model = EditorUi.BuildModel(context);
using JsonDocument document = JsonDocument.Parse(model);
JsonElement sections = document.RootElement.GetProperty("sections");

HashSet<string> sectionTitles = sections
    .EnumerateArray()
    .Select(section => section.GetProperty("title").GetString() ?? string.Empty)
    .ToHashSet(StringComparer.Ordinal);

HashSet<string> rowIds = sections
    .EnumerateArray()
    .SelectMany(section => section.GetProperty("rows").EnumerateArray())
    .Where(row => row.TryGetProperty("id", out _))
    .Select(row => row.GetProperty("id").GetString() ?? string.Empty)
    .ToHashSet(StringComparer.Ordinal);

string[] expectedSections =
[
    "Selection", "Actions", "Entity", "Transform", "Script", "MeshRenderer",
    "SpriteRenderer", "SpriteMask", "Camera", "Light", "AudioSource",
    "AudioListener", "AudioReverbZone", "VideoPlayer", "Decal", "ReflectionProbe",
    "LocalFog", "Morph", "Animation", "Animation BlendTree", "Animation IK", "Animation LOD",
    "RigidBody", "Collider", "CompoundCollider", "Joint", "CharacterController",
    "NavAgent", "NavMeshVolume", "BehaviorTree", "WheeledVehicle", "Ragdoll",
    "VfxEmitter", "RigidBody2D", "Collider2D", "Joint2D", "Components",
    "Scene (C#)", "Status",
];

string[] expectedActions =
[
    "apply-entity-csharp", "apply-csharp-transform", "apply-csharp-script",
    "apply-csharp-script-properties", "csharp-script-add-property",
    "csharp-script-remove-property", "apply-csharp-mesh-renderer",
    "csharp-mesh-material-from-asset", "apply-csharp-sprite-renderer",
    "apply-csharp-sprite-mask", "apply-csharp-camera", "apply-csharp-light",
    "apply-csharp-audio-source", "apply-csharp-video-player",
    "apply-csharp-audio-listener", "apply-csharp-audio-reverb",
    "apply-csharp-decal", "apply-csharp-reflection-probe",
    "apply-csharp-local-fog", "apply-csharp-morph", "apply-csharp-animation",
    "apply-csharp-blend-tree", "apply-csharp-animation-ik", "apply-csharp-animation-lod",
    "apply-csharp-rigidbody", "apply-csharp-collider", "apply-csharp-compound",
    "apply-csharp-joint", "apply-csharp-character-controller",
    "apply-csharp-navagent", "apply-csharp-navvolume",
    "apply-csharp-behavior-tree", "apply-csharp-wheeled-vehicle",
    "apply-csharp-ragdoll", "generate-ragdoll", "apply-csharp-vfx-emitter",
    "csharp-vfx-from-asset", "apply-csharp-rigidbody2d",
    "apply-csharp-collider2d", "apply-csharp-joint2d", "csharp-add-component",
    "csharp-remove-component",
];

string[] requiredRows =
[
    "csharp-script-prop-0", "csharp-ik-rig-present", "csharp-lod-enabled", "csharp-ragdoll-bone-count",
];

bool failed = false;
foreach (string title in expectedSections)
{
    if (!sectionTitles.Contains(title))
    {
        Console.Error.WriteLine($"missing section: {title}");
        failed = true;
    }
}

foreach (string action in expectedActions)
{
    if (!rowIds.Contains(action))
    {
        Console.Error.WriteLine($"missing action: {action}");
        failed = true;
    }
}

foreach (string row in requiredRows)
{
    if (!rowIds.Contains(row))
    {
        Console.Error.WriteLine($"missing row: {row}");
        failed = true;
    }
}

if (failed)
{
    return 1;
}

Console.WriteLine($"editor UI contract: {expectedSections.Length} sections, {expectedActions.Length} actions");
return 0;