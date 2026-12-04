#!/usr/bin/env python3
"""Generate the script component bridge from tools/scripting_components.json."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_MANIFEST = ROOT / "tools" / "scripting_components.json"
HEADER_PATH = ROOT / "src" / "script_csharp" / "generated_components.hpp"
SOURCE_PATH = ROOT / "src" / "script_csharp" / "generated_components.cpp"
CSHARP_PATH = ROOT / "managed" / "Hobi.Scripting" / "GeneratedComponents.cs"

VALUE_TYPES = {"byte", "ushort", "float", "int", "uint", "ulong", "Vector2", "Vector3",
               "Vector4", "Quaternion", "Guid128"}
FIXED_VALUE_TYPES = {"byte", "ushort", "float", "int", "uint", "Vector2"}

WHEELED_VEHICLE2D_CAPACITY = 32
WHEELED_VEHICLE2D_VALUES_PER_WHEEL = 14

NATIVE_VALUE_TYPES = {
    "byte": "std::uint8_t",
    "ushort": "std::uint16_t",
    "float": "float",
    "int": "std::int32_t",
    "uint": "std::uint32_t",
    "ulong": "std::uint64_t",
    "Vector2": "Vec2",
    "Vector3": "Vec3",
    "Vector4": "Vec4",
    "Quaternion": "Quat",
    "Guid128": "asset::AssetGuid",
}


def lower_camel(name: str) -> str:
    return name[:1].lower() + name[1:]


def native_type(field: dict) -> str:
    field_type = field["type"]
    return NATIVE_VALUE_TYPES.get(field_type, field_type)


def fixed_count(field: dict) -> int | None:
    count = field.get("fixed")
    return int(count) if count is not None else None


def fail(message: str) -> None:
    print(f"gen_csharp: {message}", file=sys.stderr)
    raise SystemExit(1)


def load_manifest(path: Path) -> dict:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        fail(f"could not read {path}: {exc}")


def validate(manifest: dict) -> None:
    enums = manifest.get("enums", [])
    components = manifest.get("components", [])
    if not isinstance(enums, list) or not isinstance(components, list):
        fail("enums and components must be arrays")

    enum_names: set[str] = set()
    for enum in enums:
        name = enum.get("name")
        underlying = enum.get("underlying")
        values = enum.get("values")
        if not name or name in enum_names:
            fail(f"invalid or duplicate enum name: {name}")
        if underlying not in {"byte", "int", "uint"}:
            fail(f"{name}: unsupported enum underlying type {underlying}")
        if not isinstance(values, list) or not values:
            fail(f"{name}: enum must have at least one value")
        normalized_values: list[dict] = []
        value_names: set[str] = set()
        used_values: set[int] = set()
        for index, item in enumerate(values):
            if isinstance(item, str):
                value_name = item
                value = index
            elif isinstance(item, dict):
                value_name = item.get("name")
                value = item.get("value", index)
            else:
                fail(f"{name}: enum values must be strings or objects")
            if not isinstance(value_name, str) or not value_name or value_name in value_names:
                fail(f"{name}: invalid or duplicate enum value name: {value_name}")
            if not isinstance(value, int) or value in used_values:
                fail(f"{name}: invalid or duplicate enum value: {value}")
            value_names.add(value_name)
            used_values.add(value)
            normalized_values.append({"name": value_name, "value": value})
        enum["values"] = normalized_values
        enum_names.add(name)

    ids: set[int] = set()
    csharp_names: set[str] = set()
    for component in components:
        component_id = component.get("id")
        native = component.get("native")
        header = component.get("header")
        csharp = component.get("csharp")
        if not isinstance(component_id, int) or component_id <= 0 or component_id in ids:
            fail(f"invalid or duplicate component id: {component_id}")
        if not native or not native.startswith("hbn::"):
            fail(f"component {component_id}: native must be an hbn:: type")
        if not header:
            fail(f"component {component_id}: header is required")
        if not csharp or csharp in csharp_names:
            fail(f"invalid or duplicate C# component name: {csharp}")
        ids.add(component_id)
        csharp_names.add(csharp)

        fields = component.get("fields")
        if not isinstance(fields, list) or not fields:
            fail(f"{csharp}: fields must be a non-empty array")
        field_names: set[str] = set()
        fixed_fields: list[dict] = []
        for field in fields:
            field_name = field.get("name")
            field_type = field.get("type")
            if not field_name or field_name in field_names:
                fail(f"{csharp}: invalid or duplicate field {field_name}")
            if field_type not in VALUE_TYPES and field_type not in enum_names:
                fail(f"{csharp}.{field_name}: unsupported field type {field_type}")
            if field.get("nativeName") is not None and not isinstance(field["nativeName"], str):
                fail(f"{csharp}.{field_name}: nativeName must be a string")
            count = fixed_count(field)
            if count is not None:
                if field_type not in FIXED_VALUE_TYPES:
                    fail(f"{csharp}.{field_name}: unsupported fixed array type {field_type}")
                if count <= 0:
                    fail(f"{csharp}.{field_name}: fixed count must be positive")
                if not field.get("countField"):
                    fail(f"{csharp}.{field_name}: fixed arrays require countField")
                if field.get("nativeArray", "vector") not in {"vector", "array"}:
                    fail(f"{csharp}.{field_name}: nativeArray must be vector or array")
                fixed_fields.append(field)
            field_names.add(field_name)
        for field in fixed_fields:
            count_field = field["countField"]
            if count_field not in field_names:
                fail(f"{csharp}.{field['name']}: unknown countField {count_field}")
            count_spec = next(candidate for candidate in fields if candidate["name"] == count_field)
            if count_spec["type"] != "int":
                fail(f"{csharp}.{field['name']}: countField {count_field} must be int")
            if field.get("nativeArray", "vector") == "array" and not count_spec.get("nativeName"):
                fail(f"{csharp}.{field['name']}: fixed native arrays require a native count field")
        if fixed_fields and not component.get("bridge"):
            fail(f"{csharp}: fixed arrays require a bridge component")
        if component.get("bridge"):
            for field in fields:
                if field["name"] in {item["countField"] for item in fixed_fields}:
                    continue
                if fixed_count(field) is not None:
                    continue
                if not field.get("nativeName"):
                    field["nativeName"] = lower_camel(field["name"])
        if component.get("wheeledVehicle2d"):
            if not component.get("bridge"):
                fail(f"{csharp}: wheeled vehicle bridges require bridge=true")
            field_names = {field["name"] for field in fields}
            for required in ("WheelCount", "MotorSpeed", "Enabled"):
                if required not in field_names:
                    fail(f"{csharp}: wheeled vehicle bridge requires {required}")


def render_header(manifest: dict) -> str:
    components = manifest["components"]
    lines = [
        "#pragma once",
        "",
        "// Generated by tools/gen_csharp.py; do not edit.",
        "",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace hbn {",
        "class World;",
        "}",
        "",
        "namespace hbn::script::generated {",
        "",
        "enum class ComponentType : std::uint32_t {",
    ]
    for component in components:
        lines.append(f"    {component['csharp']} = {component['id']},")
    lines += [
        "};",
        "",
        "int componentHas(hbn::World& world, std::uint64_t entity, ComponentType type);",
        "int componentGet(hbn::World& world, std::uint64_t entity, ComponentType type, void* data,",
        "                 std::size_t capacity);",
        "int componentSet(hbn::World& world, std::uint64_t entity, ComponentType type, const void* data,",
        "                 std::size_t capacity);",
        "int componentAdd(hbn::World& world, std::uint64_t entity, ComponentType type, const void* data,",
        "                 std::size_t capacity);",
        "int componentRemove(hbn::World& world, std::uint64_t entity, ComponentType type);",
        "std::size_t componentCount(hbn::World& world, ComponentType type);",
        "std::size_t componentQuery(hbn::World& world, ComponentType type, std::uint64_t* outEntities,",
        "                          std::size_t capacity);",
        "",
        "} // namespace hbn::script::generated",
        "",
    ]
    return "\n".join(lines)


def bridge_type_name(component: dict) -> str:
    return f"{component['csharp']}Bridge"


def is_wheeled_vehicle2d(component: dict) -> bool:
    return bool(component.get("wheeledVehicle2d"))


def bridge_field_name(field: dict) -> str:
    return lower_camel(field["name"])


def csharp_fixed_helper_name(field: dict) -> str:
    if field["name"] == "Points":
        return "Point"
    name = field["name"]
    if field["type"] == "Vector2":
        return f"{name}Point"
    return name[:-1] if name.endswith("s") else name


def render_bridge_struct(component: dict) -> list[str]:
    lines = [f"struct {bridge_type_name(component)} {{"]
    for field in component["fields"]:
        count = fixed_count(field)
        if count is not None:
            lines.append(f"    {native_type(field)} {bridge_field_name(field)}[{count}];")
        else:
            lines.append(f"    {native_type(field)} {bridge_field_name(field)};")
        if is_wheeled_vehicle2d(component) and field["name"] == "WheelCount":
            lines.append(
                f"    std::uint64_t wheelIds[{WHEELED_VEHICLE2D_CAPACITY}];"
            )
            lines.append(
                "    float wheelData"
                f"[{WHEELED_VEHICLE2D_CAPACITY * WHEELED_VEHICLE2D_VALUES_PER_WHEEL}];"
            )
    lines += ["};", ""]
    return lines


def render_wheeled_vehicle2d_bridge_functions(component: dict) -> list[str]:
    name = bridge_type_name(component)
    native = component["native"]
    motor_native = next(field["nativeName"] for field in component["fields"]
                        if field["name"] == "MotorSpeed")
    enabled_native = next(field["nativeName"] for field in component["fields"]
                          if field["name"] == "Enabled")
    values = WHEELED_VEHICLE2D_VALUES_PER_WHEEL
    capacity = WHEELED_VEHICLE2D_CAPACITY
    lines = [
        f"int componentGet{component['csharp']}(hbn::World& world, const std::uint64_t entity,",
        "                             void* data, const std::size_t capacity) {",
        f"    if (data == nullptr || capacity != sizeof({name})) {{",
        "        return 0;",
        "    }",
        "    const entt::entity handle = world.lookup(hbn::PersistentId(entity));",
        "    if (handle == entt::null) {",
        "        return 0;",
        "    }",
        f"    const auto* component = world.registry().try_get<{native}>(handle);",
        "    if (component == nullptr) {",
        "        return 0;",
        "    }",
        f"    {name} out{{}};",
        "    const std::size_t count =",
        f"        std::min<std::size_t>(component->wheels.size(), {capacity}U);",
        "    out.wheelCount = static_cast<std::int32_t>(count);",
        "    for (std::size_t index = 0; index < count; ++index) {",
        "        const auto& wheel = component->wheels[index];",
        "        out.wheelIds[index] = wheel.wheel.value;",
        f"        float* values = out.wheelData + index * {values}U;",
        "        values[0] = wheel.anchorA.x;",
        "        values[1] = wheel.anchorA.y;",
        "        values[2] = wheel.anchorB.x;",
        "        values[3] = wheel.anchorB.y;",
        "        values[4] = wheel.axis.x;",
        "        values[5] = wheel.axis.y;",
        "        values[6] = wheel.frequency;",
        "        values[7] = wheel.damping;",
        "        values[8] = wheel.enableLimit ? 1.0F : 0.0F;",
        "        values[9] = wheel.minLimit;",
        "        values[10] = wheel.maxLimit;",
        "        values[11] = wheel.enableMotor ? 1.0F : 0.0F;",
        "        values[12] = wheel.maxMotorTorque;",
        "        values[13] = wheel.drive ? 1.0F : 0.0F;",
        "    }",
        f"    out.{lower_camel('MotorSpeed')} = component->{motor_native};",
        f"    out.{lower_camel('Enabled')} = static_cast<std::uint8_t>(component->{enabled_native} ? 1 : 0);",
        "    std::memcpy(data, &out, sizeof(out));",
        "    return 1;",
        "}",
        "",
        f"int componentSet{component['csharp']}(hbn::World& world, const std::uint64_t entity,",
        "                             const void* data, const std::size_t capacity) {",
        f"    if (data == nullptr || capacity != sizeof({name})) {{",
        "        return 0;",
        "    }",
        "    const entt::entity handle = world.lookup(hbn::PersistentId(entity));",
        "    if (handle == entt::null) {",
        "        return 0;",
        "    }",
        f"    auto* component = world.registry().try_get<{native}>(handle);",
        "    if (component == nullptr) {",
        "        return 0;",
        "    }",
        f"    {name} in{{}};",
        "    std::memcpy(&in, data, sizeof(in));",
        f"    const std::size_t count = static_cast<std::size_t>(",
        f"        std::clamp(in.wheelCount, 0, {capacity}));",
        "    component->wheels.resize(count);",
        "    for (std::size_t index = 0; index < count; ++index) {",
        "        auto& wheel = component->wheels[index];",
        "        const float* values = in.wheelData + index * " + str(values) + "U;",
        "        wheel.wheel = hbn::PersistentId(in.wheelIds[index]);",
        "        wheel.anchorA = {values[0], values[1]};",
        "        wheel.anchorB = {values[2], values[3]};",
        "        wheel.axis = {values[4], values[5]};",
        "        wheel.frequency = values[6];",
        "        wheel.damping = values[7];",
        "        wheel.enableLimit = values[8] != 0.0F;",
        "        wheel.minLimit = values[9];",
        "        wheel.maxLimit = values[10];",
        "        wheel.enableMotor = values[11] != 0.0F;",
        "        wheel.maxMotorTorque = values[12];",
        "        wheel.drive = values[13] != 0.0F;",
        "    }",
        f"    component->{motor_native} = in.{lower_camel('MotorSpeed')};",
        f"    component->{enabled_native} = in.{lower_camel('Enabled')} != 0;",
        "    return 1;",
        "}",
        "",
    ]
    return lines


def render_bridge_functions(component: dict) -> list[str]:
    if is_wheeled_vehicle2d(component):
        return render_wheeled_vehicle2d_bridge_functions(component)
    name = bridge_type_name(component)
    native = component["native"]
    fields = component["fields"]
    fixed_fields = [field for field in fields if fixed_count(field) is not None]
    fixed_count_names = {field["countField"] for field in fixed_fields}
    lines = [
        f"int componentGet{component['csharp']}(hbn::World& world, const std::uint64_t entity,",
        "                             void* data, const std::size_t capacity) {",
        f"    if (data == nullptr || capacity != sizeof({name})) {{",
        "        return 0;",
        "    }",
        "    const entt::entity handle = world.lookup(hbn::PersistentId(entity));",
        "    if (handle == entt::null) {",
        "        return 0;",
        "    }",
        f"    const auto* component = world.registry().try_get<{native}>(handle);",
        "    if (component == nullptr) {",
        "        return 0;",
        "    }",
        f"    {name} out{{}};",
    ]
    for field in fields:
        if fixed_count(field) is not None or field["name"] in fixed_count_names:
            continue
        bridge_name = bridge_field_name(field)
        native_name = field["nativeName"]
        if field.get("nativeBool"):
            lines.append(
                f"    out.{bridge_name} = static_cast<std::uint8_t>(component->{native_name} ? 1 : 0);"
            )
        else:
            lines.append(f"    out.{bridge_name} = component->{native_name};")
    for field in fixed_fields:
        count_spec = next(candidate for candidate in fields
                          if candidate["name"] == field["countField"])
        count_name = bridge_field_name(count_spec)
        bridge_name = bridge_field_name(field)
        native_name = field["nativeName"]
        capacity = fixed_count(field)
        count_native = count_spec.get("nativeName")
        if count_native:
            lines.append(
                f"    out.{count_name} = static_cast<std::int32_t>(std::min<std::size_t>("
                f"static_cast<std::size_t>(component->{count_native}), {capacity}U));"
            )
        else:
            lines.append(
                f"    out.{count_name} = static_cast<std::int32_t>("
                f"std::min<std::size_t>(component->{native_name}.size(), {capacity}U));"
            )
        lines.append(
            f"    std::copy_n(component->{native_name}.begin(), "
            f"static_cast<std::size_t>(out.{count_name}), out.{bridge_name});"
        )
    lines += [
        "    std::memcpy(data, &out, sizeof(out));",
        "    return 1;",
        "}",
        "",
        f"int componentSet{component['csharp']}(hbn::World& world, const std::uint64_t entity,",
        "                             const void* data, const std::size_t capacity) {",
        f"    if (data == nullptr || capacity != sizeof({name})) {{",
        "        return 0;",
        "    }",
        "    const entt::entity handle = world.lookup(hbn::PersistentId(entity));",
        "    if (handle == entt::null) {",
        "        return 0;",
        "    }",
        f"    auto* component = world.registry().try_get<{native}>(handle);",
        "    if (component == nullptr) {",
        "        return 0;",
        "    }",
        f"    {name} in{{}};",
        "    std::memcpy(&in, data, sizeof(in));",
    ]
    for field in fields:
        if fixed_count(field) is not None or field["name"] in fixed_count_names:
            continue
        bridge_name = bridge_field_name(field)
        native_name = field["nativeName"]
        if field.get("nativeBool"):
            lines.append(f"    component->{native_name} = in.{bridge_name} != 0;")
        else:
            lines.append(f"    component->{native_name} = in.{bridge_name};")
    for field in fixed_fields:
        count_spec = next(candidate for candidate in fields
                          if candidate["name"] == field["countField"])
        count_name = bridge_field_name(count_spec)
        bridge_name = bridge_field_name(field)
        native_name = field["nativeName"]
        capacity = fixed_count(field)
        count_native = count_spec.get("nativeName")
        lines.append(
            f"    const std::int32_t {count_name} = std::clamp(in.{count_name}, 0, {capacity});"
        )
        if field.get("nativeArray", "vector") == "array":
            lines += [
                f"    std::fill(component->{native_name}.begin(), component->{native_name}.end(), 0);",
                f"    std::copy_n(in.{bridge_name}, static_cast<std::size_t>({count_name}),",
                f"                component->{native_name}.begin());",
            ]
            if count_native:
                lines.append(
                    f"    component->{count_native} = "
                    f"static_cast<decltype(component->{count_native})>({count_name});"
                )
        else:
            lines.append(
                f"    component->{native_name}.assign(in.{bridge_name}, "
                f"in.{bridge_name} + {count_name});"
            )
    lines += [
        "    return 1;",
        "}",
        "",
    ]
    return lines


def render_source(manifest: dict) -> str:
    components = manifest["components"]
    includes = sorted({component["header"] for component in components})
    lines = [
        '#include "generated_components.hpp"',
        "",
    ]
    for header in includes:
        lines.append(f"#include <{header}>")
    lines += [
        "",
        "#include <hbn/world/world.hpp>",
        "",
        "#include <algorithm>",
        "#include <cstring>",
        "#include <type_traits>",
        "",
        "namespace hbn::script::generated {",
        "namespace {",
        "",
        "template <typename T> constexpr void validateComponentType() {",
        "    static_assert(std::is_trivially_copyable_v<T>);",
        "    static_assert(std::is_standard_layout_v<T>);",
        "}",
        "",
        "template <typename T> int componentHasImpl(hbn::World& world, const std::uint64_t entity) {",
        "    validateComponentType<T>();",
        "    const entt::entity handle = world.lookup(hbn::PersistentId(entity));",
        "    return handle != entt::null && world.registry().try_get<T>(handle) != nullptr ? 1 : 0;",
        "}",
        "",
        "template <typename T>",
        "int componentHasNonPodImpl(hbn::World& world, const std::uint64_t entity) {",
        "    const entt::entity handle = world.lookup(hbn::PersistentId(entity));",
        "    return handle != entt::null && world.registry().try_get<T>(handle) != nullptr ? 1 : 0;",
        "}",
        "",
        "template <typename T>",
        "int componentGetImpl(hbn::World& world, const std::uint64_t entity, void* data,",
        "                     const std::size_t capacity) {",
        "    validateComponentType<T>();",
        "    if (data == nullptr || capacity != sizeof(T)) {",
        "        return 0;",
        "    }",
        "    const entt::entity handle = world.lookup(hbn::PersistentId(entity));",
        "    if (handle == entt::null) {",
        "        return 0;",
        "    }",
        "    const auto* component = world.registry().try_get<T>(handle);",
        "    if (component == nullptr) {",
        "        return 0;",
        "    }",
        "    std::memcpy(data, component, sizeof(T));",
        "    return 1;",
        "}",
        "",
        "template <typename T>",
        "int componentSetImpl(hbn::World& world, const std::uint64_t entity, const void* data,",
        "                     const std::size_t capacity) {",
        "    validateComponentType<T>();",
        "    if (data == nullptr || capacity != sizeof(T)) {",
        "        return 0;",
        "    }",
        "    const entt::entity handle = world.lookup(hbn::PersistentId(entity));",
        "    if (handle == entt::null) {",
        "        return 0;",
        "    }",
        "    auto* component = world.registry().try_get<T>(handle);",
        "    if (component == nullptr) {",
        "        return 0;",
        "    }",
        "    std::memcpy(component, data, sizeof(T));",
        "    return 1;",
        "}",
        "",
        "template <typename T>",
        "int componentAddImpl(hbn::World& world, const std::uint64_t entity, const void* data,",
        "                     const std::size_t capacity) {",
        "    validateComponentType<T>();",
        "    const hbn::PersistentId id(entity);",
        "    if (!id.valid() || data == nullptr || capacity != sizeof(T)) {",
        "        return 0;",
        "    }",
        "    T value;",
        "    std::memcpy(&value, data, sizeof(T));",
        "    world.commands().withComponent(",
        "        id, [value](entt::registry& registry, const entt::entity handle) {",
        "            registry.emplace_or_replace<T>(handle, value);",
        "        });",
        "    return 1;",
        "}",
        "",
        "template <typename T>",
        "int componentRemoveImpl(hbn::World& world, const std::uint64_t entity) {",
        "    validateComponentType<T>();",
        "    const hbn::PersistentId id(entity);",
        "    if (!id.valid()) {",
        "        return 0;",
        "    }",
        "    world.commands().withComponent(",
        "        id, [](entt::registry& registry, const entt::entity handle) {",
        "            registry.remove<T>(handle);",
        "        });",
        "    return 1;",
        "}",
        "",
        "template <typename T> std::size_t componentCountImpl(hbn::World& world) {",
        "    std::size_t count = 0;",
        "    for (const entt::entity handle :",
        "         world.registry().view<const T, const hbn::PersistentId>()) {",
        "        (void)handle;",
        "        ++count;",
        "    }",
        "    return count;",
        "}",
        "",
        "template <typename T>",
        "std::size_t componentQueryImpl(hbn::World& world, std::uint64_t* outEntities,",
        "                              const std::size_t capacity) {",
        "    std::size_t total = 0;",
        "    std::size_t written = 0;",
        "    for (const entt::entity handle :",
        "         world.registry().view<const T, const hbn::PersistentId>()) {",
        "        if (written < capacity && outEntities != nullptr) {",
        "            const auto& id = world.registry().get<const hbn::PersistentId>(handle);",
        "            outEntities[written++] = id.value;",
        "        }",
        "        ++total;",
        "    }",
        "    return total;",
        "}",
        "",
    ]
    for component in components:
        if component.get("bridge"):
            lines += render_bridge_struct(component)
    for component in components:
        if component.get("bridge"):
            lines += render_bridge_functions(component)
    lines += [
        "} // namespace",
        "",
        "int componentHas(hbn::World& world, const std::uint64_t entity, const ComponentType type) {",
        "    switch (type) {",
    ]
    for component in components:
        lines += [
            f"    case ComponentType::{component['csharp']}:",
            (
                f"        return componentHasNonPodImpl<{component['native']}>(world, entity);"
                if component.get("bridge")
                else f"        return componentHasImpl<{component['native']}>(world, entity);"
            ),
        ]
    lines += [
        "    }",
        "    return 0;",
        "}",
        "",
        "int componentGet(hbn::World& world, const std::uint64_t entity, const ComponentType type,",
        "                 void* data, const std::size_t capacity) {",
        "    switch (type) {",
    ]
    for component in components:
        if component.get("bridge"):
            call = f"componentGet{component['csharp']}(world, entity, data, capacity)"
        else:
            call = f"componentGetImpl<{component['native']}>(world, entity, data, capacity)"
        lines += [
            f"    case ComponentType::{component['csharp']}:",
            f"        return {call};",
        ]
    lines += [
        "    }",
        "    return 0;",
        "}",
        "",
        "int componentSet(hbn::World& world, const std::uint64_t entity, const ComponentType type,",
        "                 const void* data, const std::size_t capacity) {",
        "    switch (type) {",
    ]
    for component in components:
        if component.get("bridge"):
            call = f"componentSet{component['csharp']}(world, entity, data, capacity)"
        else:
            call = f"componentSetImpl<{component['native']}>(world, entity, data, capacity)"
        lines += [
            f"    case ComponentType::{component['csharp']}:",
            f"        return {call};",
        ]
    lines += [
        "    }",
        "    return 0;",
        "}",
        "",
        "int componentAdd(hbn::World& world, const std::uint64_t entity, const ComponentType type,",
        "                 const void* data, const std::size_t capacity) {",
        "    switch (type) {",
    ]
    for component in components:
        lines.append(f"    case ComponentType::{component['csharp']}:")
        if component.get("bridge"):
            lines.append("        return 0;")
        else:
            lines.append(
                f"        return componentAddImpl<{component['native']}>(world, entity, data, capacity);"
            )
    lines += [
        "    }",
        "    return 0;",
        "}",
        "",
        "int componentRemove(hbn::World& world, const std::uint64_t entity, const ComponentType type) {",
        "    switch (type) {",
    ]
    for component in components:
        lines.append(f"    case ComponentType::{component['csharp']}:")
        if component.get("bridge"):
            lines.append("        return 0;")
        else:
            lines.append(
                f"        return componentRemoveImpl<{component['native']}>(world, entity);"
            )
    lines += [
        "    }",
        "    return 0;",
        "}",
        "",
        "std::size_t componentCount(hbn::World& world, const ComponentType type) {",
        "    switch (type) {",
    ]
    for component in components:
        lines += [
            f"    case ComponentType::{component['csharp']}:",
            f"        return componentCountImpl<{component['native']}>(world);",
        ]
    lines += [
        "    }",
        "    return 0;",
        "}",
        "",
        "std::size_t componentQuery(hbn::World& world, const ComponentType type,",
        "                          std::uint64_t* outEntities, const std::size_t capacity) {",
        "    switch (type) {",
    ]
    for component in components:
        lines += [
            f"    case ComponentType::{component['csharp']}:",
            f"        return componentQueryImpl<{component['native']}>(world, outEntities, capacity);",
        ]
    lines += [
        "    }",
        "    return 0;",
        "}",
        "",
        "} // namespace hbn::script::generated",
        "",
    ]
    return "\n".join(lines)


def render_csharp_wheeled_vehicle2d_wheel() -> list[str]:
    return [
        "[StructLayout(LayoutKind.Sequential, Pack = 4)]",
        "public struct WheeledVehicle2DWheel",
        "{",
        "    public ulong Wheel;",
        "    public Vector2 AnchorA;",
        "    public Vector2 AnchorB;",
        "    public Vector2 Axis;",
        "    public float Frequency;",
        "    public float Damping;",
        "    public byte EnableLimit;",
        "    public float MinLimit;",
        "    public float MaxLimit;",
        "    public byte EnableMotor;",
        "    public float MaxMotorTorque;",
        "    public byte Drive;",
        "}",
        "",
    ]


def render_csharp_wheeled_vehicle2d(component: dict) -> list[str]:
    capacity = WHEELED_VEHICLE2D_CAPACITY
    values = WHEELED_VEHICLE2D_VALUES_PER_WHEEL
    data_size = capacity * values
    return [
        "[StructLayout(LayoutKind.Sequential, Pack = 8)]",
        "public unsafe struct WheeledVehicle2D",
        "{",
        "    public int WheelCount;",
        f"    public fixed ulong WheelIds[{capacity}];",
        f"    public fixed float WheelData[{data_size}];",
        "    public float MotorSpeed;",
        "    public byte Enabled;",
        "",
        f"    public const int WheelCapacity = {capacity};",
        f"    public const int WheelValueCount = {values};",
        "",
        "    public WheeledVehicle2DWheel GetWheel(int index)",
        "    {",
        "        if (index < 0 || index >= WheelCount || index >= WheelCapacity)",
        "            throw new ArgumentOutOfRangeException(nameof(index));",
        "        fixed (ulong* ids = WheelIds)",
        "        fixed (float* data = WheelData)",
        "        {",
        "            int offset = index * WheelValueCount;",
        "            return new WheeledVehicle2DWheel",
        "            {",
        "                Wheel = ids[index],",
        "                AnchorA = new Vector2(data[offset], data[offset + 1]),",
        "                AnchorB = new Vector2(data[offset + 2], data[offset + 3]),",
        "                Axis = new Vector2(data[offset + 4], data[offset + 5]),",
        "                Frequency = data[offset + 6],",
        "                Damping = data[offset + 7],",
        "                EnableLimit = (byte)(data[offset + 8] != 0.0F ? 1 : 0),",
        "                MinLimit = data[offset + 9],",
        "                MaxLimit = data[offset + 10],",
        "                EnableMotor = (byte)(data[offset + 11] != 0.0F ? 1 : 0),",
        "                MaxMotorTorque = data[offset + 12],",
        "                Drive = (byte)(data[offset + 13] != 0.0F ? 1 : 0),",
        "            };",
        "        }",
        "    }",
        "",
        "    public void SetWheel(int index, WheeledVehicle2DWheel value)",
        "    {",
        "        if (index < 0 || index >= WheelCapacity)",
        "            throw new ArgumentOutOfRangeException(nameof(index));",
        "        if (index >= WheelCount)",
        "            WheelCount = index + 1;",
        "        fixed (ulong* ids = WheelIds)",
        "        fixed (float* data = WheelData)",
        "        {",
        "            int offset = index * WheelValueCount;",
        "            ids[index] = value.Wheel;",
        "            data[offset] = value.AnchorA.X;",
        "            data[offset + 1] = value.AnchorA.Y;",
        "            data[offset + 2] = value.AnchorB.X;",
        "            data[offset + 3] = value.AnchorB.Y;",
        "            data[offset + 4] = value.Axis.X;",
        "            data[offset + 5] = value.Axis.Y;",
        "            data[offset + 6] = value.Frequency;",
        "            data[offset + 7] = value.Damping;",
        "            data[offset + 8] = value.EnableLimit != 0 ? 1.0F : 0.0F;",
        "            data[offset + 9] = value.MinLimit;",
        "            data[offset + 10] = value.MaxLimit;",
        "            data[offset + 11] = value.EnableMotor != 0 ? 1.0F : 0.0F;",
        "            data[offset + 12] = value.MaxMotorTorque;",
        "            data[offset + 13] = value.Drive != 0 ? 1.0F : 0.0F;",
        "        }",
        "    }",
        "}",
        "",
    ]


def render_csharp(manifest: dict) -> str:
    enums = manifest.get("enums", [])
    components = manifest["components"]
    lines = [
        "// Generated by tools/gen_csharp.py; do not edit.",
        "using System;",
        "using System.Numerics;",
        "using System.Runtime.InteropServices;",
        "",
        "namespace Hobi.Scripting.Components;",
        "",
    ]
    for enum in enums:
        lines.append(f"public enum {enum['name']} : {enum['underlying']}")
        lines.append("{")
        for index, entry in enumerate(enum["values"]):
            value = entry["name"]
            if entry["value"] != index:
                value = f"{value} = {entry['value']}"
            comma = "," if index + 1 < len(enum["values"]) else ""
            lines.append(f"    {value}{comma}")
        lines += ["}", ""]

    if any(is_wheeled_vehicle2d(component) for component in components):
        lines += render_csharp_wheeled_vehicle2d_wheel()

    if any(field["type"] == "Guid128" for component in components
           for field in component["fields"]):
        lines += [
            "[StructLayout(LayoutKind.Sequential, Pack = 4)]",
            "public struct Guid128",
            "{",
            "    public uint A;",
            "    public uint B;",
            "    public uint C;",
            "    public uint D;",
            "",
            "    public static Guid128 FromHex(string hex)",
            "    {",
            "        if (hex.Length != 32)",
            "            throw new ArgumentException(\"guid must contain 32 hex characters\", nameof(hex));",
            "        byte[] bytes = Convert.FromHexString(hex);",
            "        return new Guid128",
            "        {",
            "            A = BitConverter.ToUInt32(bytes, 0),",
            "            B = BitConverter.ToUInt32(bytes, 4),",
            "            C = BitConverter.ToUInt32(bytes, 8),",
            "            D = BitConverter.ToUInt32(bytes, 12),",
            "        };",
            "    }",
            "",
            "    public override string ToString()",
            "    {",
            "        byte[] bytes = new byte[16];",
            "        BitConverter.GetBytes(A).CopyTo(bytes, 0);",
            "        BitConverter.GetBytes(B).CopyTo(bytes, 4);",
            "        BitConverter.GetBytes(C).CopyTo(bytes, 8);",
            "        BitConverter.GetBytes(D).CopyTo(bytes, 12);",
            "        return Convert.ToHexString(bytes).ToLowerInvariant();",
            "    }",
            "}",
            "",
        ]

    for component in components:
        if is_wheeled_vehicle2d(component):
            lines += render_csharp_wheeled_vehicle2d(component)
            continue
        has_fixed = any(fixed_count(field) is not None for field in component["fields"])
        pack = 8 if any(field["type"] == "ulong" for field in component["fields"]) else 4
        lines += [
            f"[StructLayout(LayoutKind.Sequential, Pack = {pack})]",
            f"public {'unsafe ' if has_fixed else ''}struct {component['csharp']}",
            "{",
        ]
        for field in component["fields"]:
            count = fixed_count(field)
            if count is not None:
                fixed_type = "float" if field["type"] == "Vector2" else field["type"]
                fixed_length = count * 2 if field["type"] == "Vector2" else count
                lines.append(f"    public fixed {fixed_type} {field['name']}[{fixed_length}];")
            else:
                lines.append(f"    public {field['type']} {field['name']};")
        for field in component["fields"]:
            count = fixed_count(field)
            if count is None:
                continue
            count_field = field["countField"]
            helper = csharp_fixed_helper_name(field)
            is_vector = field["type"] == "Vector2"
            fixed_type = "float" if is_vector else field["type"]
            getter = "Vector2" if is_vector else field["type"]
            if is_vector:
                get_lines = [
                    f"        fixed ({fixed_type}* data = {field['name']})",
                    "        {",
                    "            return new Vector2(data[index * 2], data[index * 2 + 1]);",
                    "        }",
                ]
                set_lines = [
                    f"        fixed ({fixed_type}* data = {field['name']})",
                    "        {",
                    "            data[index * 2] = value.X;",
                    "            data[index * 2 + 1] = value.Y;",
                    "        }",
                ]
            else:
                get_lines = [
                    f"        fixed ({fixed_type}* data = {field['name']})",
                    "        {",
                    "            return data[index];",
                    "        }",
                ]
                set_lines = [
                    f"        fixed ({fixed_type}* data = {field['name']})",
                    "        {",
                    "            data[index] = value;",
                    "        }",
                ]
            lines += [
                "",
                f"    public const int {helper}Capacity = {count};",
                "",
                f"    public {getter} Get{helper}(int index)",
                "    {",
                f"        if (index < 0 || index >= {count_field} || index >= {helper}Capacity)",
                "            throw new ArgumentOutOfRangeException(nameof(index));",
                *get_lines,
                "    }",
                "",
                f"    public void Set{helper}(int index, {getter} value)",
                "    {",
                f"        if (index < 0 || index >= {helper}Capacity)",
                "            throw new ArgumentOutOfRangeException(nameof(index));",
                *set_lines,
                "    }",
            ]
        lines += ["}", ""]

    lines += [
        "internal static class ComponentRegistry",
        "{",
        "    public static uint IdOf<T>() where T : unmanaged",
        "    {",
    ]
    for component in components:
        lines.append(
            f"        if (typeof(T) == typeof({component['csharp']})) "
            f"return {component['id']};"
        )
    lines += [
        '        throw new NotSupportedException(',
        '            $"script component type is not registered: {typeof(T).FullName}");',
        "    }",
        "",
        "    public static bool IsBridge<T>() where T : unmanaged",
        "    {",
    ]
    for component in components:
        if component.get("bridge"):
            lines.append(
                f"        if (typeof(T) == typeof({component['csharp']})) return true;"
            )
    lines += [
        "        return false;",
        "    }",
        "}",
        "",
    ]
    return "\n".join(lines)


def write_or_check(path: Path, content: str, check: bool) -> bool:
    if check:
        try:
            existing = path.read_text(encoding="utf-8")
        except OSError:
            print(f"gen_csharp: missing generated file {path}", file=sys.stderr)
            return False
        if existing != content:
            print(f"gen_csharp: stale generated file {path}", file=sys.stderr)
            return False
        return True
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="\n") as output:
        output.write(content)
    print(f"gen_csharp: wrote {path.relative_to(ROOT)}")
    return True


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()

    manifest = load_manifest(args.manifest)
    validate(manifest)
    outputs = [
        (HEADER_PATH, render_header(manifest)),
        (SOURCE_PATH, render_source(manifest)),
        (CSHARP_PATH, render_csharp(manifest)),
    ]
    ok = True
    for path, content in outputs:
        ok = write_or_check(path, content, args.check) and ok
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
