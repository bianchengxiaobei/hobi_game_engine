#include <parcel/scene/component_codec.hpp>
#include <parcel/scene/scene_data.hpp>

#include <cstdio>
#include <span>
#include <string>
#include <vector>

namespace hbn::ai0 {

struct NavAgentProbe {
    float speed = 0.0f;
    std::string label;
};

} // namespace hbn::ai0

namespace parcel::scene {

template <> struct ComponentCodec<hbn::ai0::NavAgentProbe> {
    static constexpr ComponentTypeId type_id = 25;
    static constexpr std::string_view type_name = "NavAgentProbe";
    static constexpr std::uint32_t schema_version = 1;

    static Result<std::vector<std::byte>> Encode(const hbn::ai0::NavAgentProbe& value) {
        serialize::BinaryWriter writer;
        PARCEL_TRY(writer.WriteF32(value.speed));
        PARCEL_TRY(writer.WriteString(value.label));
        return writer.Release();
    }

    static Result<hbn::ai0::NavAgentProbe> Decode(std::span<const std::byte> payload) {
        serialize::BinaryReader reader(payload);
        hbn::ai0::NavAgentProbe value;
        PARCEL_TRY_ASSIGN(value.speed, reader.ReadF32());
        PARCEL_TRY_DECL(std::string_view, label, reader.ReadString());
        value.label.assign(label);
        if (!reader.IsAtEnd()) {
            return core::MakeError(core::ErrorCode::Corrupt, "probe payload has trailing bytes");
        }
        return value;
    }
};

} // namespace parcel::scene

bool runParcelSpike() {
    std::printf("[ai0] Parcel type 25 component spike\n");

    parcel::scene::ComponentRegistry registry;
    if (!parcel::scene::RegisterComponent<hbn::ai0::NavAgentProbe>(registry)) {
        std::fprintf(stderr, "[ai0] parcel: register component failed\n");
        return false;
    }

    hbn::ai0::NavAgentProbe source;
    source.speed = 3.5f;
    source.label = "guard";

    auto payload = parcel::scene::ComponentCodec<hbn::ai0::NavAgentProbe>::Encode(source);
    if (!payload) {
        std::fprintf(stderr, "[ai0] parcel: encode failed\n");
        return false;
    }

    parcel::scene::SceneData scene;
    parcel::scene::SceneEntityRecord entity;
    entity.id = parcel::scene::SceneEntityId{1};
    entity.name = "probe";
    scene.entities.push_back(entity);

    parcel::scene::ComponentChunk chunk;
    chunk.type = parcel::scene::ComponentCodec<hbn::ai0::NavAgentProbe>::type_id;
    chunk.schema_version = parcel::scene::ComponentCodec<hbn::ai0::NavAgentProbe>::schema_version;
    chunk.owners.push_back(entity.id);
    chunk.payloads.push_back(std::move(payload).Value());
    scene.components.push_back(std::move(chunk));

    if (!parcel::scene::ValidateScene(scene, registry)) {
        std::fprintf(stderr, "[ai0] parcel: validate scene failed\n");
        return false;
    }

    auto encoded = parcel::scene::EncodeScene(scene, registry);
    if (!encoded) {
        std::fprintf(stderr, "[ai0] parcel: encode scene failed\n");
        return false;
    }
    const auto bytes = std::span<const std::byte>(encoded.Value().data(), encoded.Value().size());

    auto decoded = parcel::scene::DecodeScene(bytes, registry);
    if (!decoded) {
        std::fprintf(stderr, "[ai0] parcel: decode scene failed\n");
        return false;
    }

    const parcel::scene::ComponentChunk* decodedChunk =
        decoded.Value().FindComponent(parcel::scene::ComponentCodec<hbn::ai0::NavAgentProbe>::type_id);
    if (decodedChunk == nullptr || decodedChunk->payloads.size() != 1) {
        std::fprintf(stderr, "[ai0] parcel: decoded chunk missing\n");
        return false;
    }

    auto decodedValue = parcel::scene::ComponentCodec<hbn::ai0::NavAgentProbe>::Decode(
        decodedChunk->payloads.front());
    if (!decodedValue || decodedValue.Value().speed != source.speed ||
        decodedValue.Value().label != source.label) {
        std::fprintf(stderr, "[ai0] parcel: decoded value mismatch\n");
        return false;
    }

    std::printf("[ai0] parcel ok: type=%u bytes=%zu label=%s\n",
                static_cast<unsigned>(decodedChunk->type), bytes.size(),
                decodedValue.Value().label.c_str());
    return true;
}
