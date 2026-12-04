#include <hbn/asset/asset_variant.hpp>

#include <hbn/asset/render_assets.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <utility>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::asset {
namespace {

bool GSetError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::optional<AssetGuid> ParseGuid(std::string_view text) {
    if (text.size() != 32U) {
        return std::nullopt;
    }
    AssetGuid guid;
    for (std::size_t index = 0; index < 16U; ++index) {
        const auto hex = [](const char character) -> int {
            if (character >= '0' && character <= '9') {
                return character - '0';
            }
            if (character >= 'a' && character <= 'f') {
                return character - 'a' + 10;
            }
            if (character >= 'A' && character <= 'F') {
                return character - 'A' + 10;
            }
            return -1;
        };
        const int high = hex(text[index * 2U]);
        const int low = hex(text[index * 2U + 1U]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        guid.bytes[index] = static_cast<std::uint8_t>((high << 4) | low);
    }
    return guid;
}

#if defined(HBN_HAS_PARCEL)

bool ReadString(const parcel::assets::JsonValue& value, std::string_view context, std::string& out,
                std::string* error) {
    if (!value.IsString()) {
        return GSetError(error, std::string(context) + " must be a string");
    }
    out = value.string_value;
    return true;
}

bool ReadGuid(const parcel::assets::JsonValue& value, std::string_view context, AssetGuid& out,
              std::string* error) {
    if (!value.IsString()) {
        return GSetError(error, std::string(context) + " must be a GUID string");
    }
    const auto parsed = ParseGuid(value.string_value);
    if (!parsed.has_value()) {
        return GSetError(error, std::string(context) + " is not a valid GUID");
    }
    out = *parsed;
    return true;
}

bool ReadU32(const parcel::assets::JsonValue& value, std::string_view context, std::uint32_t& out,
             std::string* error) {
    if (!value.IsNumber() || value.number_value < 0.0 ||
        value.number_value > std::numeric_limits<std::uint32_t>::max() ||
        std::floor(value.number_value) != value.number_value) {
        return GSetError(error, std::string(context) + " must be an unsigned integer");
    }
    out = static_cast<std::uint32_t>(value.number_value);
    return true;
}

bool ReadFloat(const parcel::assets::JsonValue& value, std::string_view context, float& out,
               std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value)) {
        return GSetError(error, std::string(context) + " must be a finite number");
    }
    out = static_cast<float>(value.number_value);
    return true;
}

#endif

struct StateEntry {
    AssetGuid logical{};
    std::string active;
    AssetGuid activePhysical{};
    AssetHandle activeHandle{};
    VariantStatus status;
    AssetHandle pending{};
    AssetGuid pendingPhysical{};
    AssetKind pendingKind = AssetKind::Raw;
    bool hasPending = false;
};

std::optional<AssetKind> KindFromType(const std::string_view type) {
    if (type == "MeshAsset") {
        return AssetKind::Mesh;
    }
    if (type == "TextureAsset") {
        return AssetKind::Texture;
    }
    if (type == "MaterialAsset") {
        return AssetKind::Material;
    }
    if (type == "SpriteAsset" || type == "SpriteSheetAsset") {
        return AssetKind::Sprite;
    }
    return std::nullopt;
}

} // namespace

struct AssetCatalogService::Impl {
    std::string path;
    std::vector<AssetVariantSet> assets;
    struct Group {
        std::string name;
        std::vector<std::string> assets;
    };
    std::vector<Group> groups;
    struct MeshLod {
        AssetGuid guid{};
        std::vector<std::pair<std::uint32_t, float>> lods;
    };
    std::vector<MeshLod> meshLods;
};

#if defined(HBN_HAS_PARCEL)

bool ParseCatalogJson(const std::string& text, const std::string_view path,
                      AssetCatalogService::Impl& catalog, std::string* error) {
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return GSetError(error, "failed to parse asset catalog " + std::string(path) + ": " +
                                    parsed.GetError().ToString());
    }
    const parcel::assets::JsonValue& root = parsed.Value();
    if (!root.IsObject()) {
        return GSetError(error, "asset catalog root must be an object");
    }
    const parcel::assets::JsonValue* schema = root.Find("schema");
    std::uint32_t schemaValue = 0;
    if (schema == nullptr || !ReadU32(*schema, "schema", schemaValue, error) || schemaValue != 1U) {
        return GSetError(error, "asset catalog schema must be 1");
    }

    const parcel::assets::JsonValue* assets = root.Find("assets");
    if (assets == nullptr || !assets->IsObject()) {
        return GSetError(error, "asset catalog assets must be an object");
    }
    for (const auto& [key, value] : assets->object_value) {
        const auto logical = ParseGuid(key);
        if (!logical.has_value()) {
            return GSetError(error, "asset catalog contains an invalid logical GUID: " + key);
        }
        if (!value.IsObject()) {
            return GSetError(error, "asset catalog entry must be an object: " + key);
        }
        AssetVariantSet set;
        set.logical = *logical;
        const parcel::assets::JsonValue* source = value.Find("source");
        if (source == nullptr ||
            !ReadString(*source, "assets[" + key + "].source", set.source, error)) {
            return false;
        }
        const parcel::assets::JsonValue* variants = value.Find("variants");
        if (variants == nullptr || !variants->IsArray() || variants->array_value.empty()) {
            return GSetError(error, "assets[" + key + "].variants must be a non-empty array");
        }
        bool hasDefault = false;
        for (std::size_t index = 0; index < variants->array_value.size(); ++index) {
            const parcel::assets::JsonValue& entry = variants->array_value[index];
            const std::string context =
                "assets[" + key + "].variants[" + std::to_string(index) + "]";
            if (!entry.IsObject()) {
                return GSetError(error, context + " must be an object");
            }
            AssetVariantEntry variant;
            const parcel::assets::JsonValue* name = entry.Find("name");
            const parcel::assets::JsonValue* guid = entry.Find("guid");
            const parcel::assets::JsonValue* address = entry.Find("address");
            if (name == nullptr || !ReadString(*name, context + ".name", variant.name, error) ||
                variant.name.empty()) {
                return GSetError(error, context + ".name must be a non-empty string");
            }
            if (guid == nullptr || !ReadGuid(*guid, context + ".guid", variant.guid, error)) {
                return false;
            }
            if (address == nullptr ||
                !ReadString(*address, context + ".address", variant.address, error)) {
                return false;
            }
            if (variant.name == "default") {
                hasDefault = true;
            }
            const auto duplicate = std::find_if(
                set.variants.begin(), set.variants.end(),
                [&](const AssetVariantEntry& existing) { return existing.name == variant.name; });
            if (duplicate != set.variants.end()) {
                return GSetError(error, context + ".name is duplicated");
            }
            set.variants.push_back(std::move(variant));
        }
        if (!hasDefault) {
            return GSetError(error, "assets[" + key + "] is missing the default variant");
        }
        const auto duplicate = std::find_if(
            catalog.assets.begin(), catalog.assets.end(),
            [&](const AssetVariantSet& existing) { return existing.logical == set.logical; });
        if (duplicate != catalog.assets.end()) {
            return GSetError(error, "asset catalog contains a duplicate logical GUID: " + key);
        }
        catalog.assets.push_back(std::move(set));
    }

    if (const parcel::assets::JsonValue* groups = root.Find("groups"); groups != nullptr) {
        if (!groups->IsArray()) {
            return GSetError(error, "asset catalog groups must be an array");
        }
        for (std::size_t index = 0; index < groups->array_value.size(); ++index) {
            const parcel::assets::JsonValue& entry = groups->array_value[index];
            const std::string context = "groups[" + std::to_string(index) + "]";
            if (!entry.IsObject()) {
                return GSetError(error, context + " must be an object");
            }
            AssetCatalogService::Impl::Group group;
            const parcel::assets::JsonValue* name = entry.Find("name");
            const parcel::assets::JsonValue* members = entry.Find("assets");
            if (name == nullptr || !ReadString(*name, context + ".name", group.name, error) ||
                group.name.empty()) {
                return GSetError(error, context + ".name must be a non-empty string");
            }
            if (members == nullptr || !members->IsArray()) {
                return GSetError(error, context + ".assets must be an array");
            }
            for (std::size_t memberIndex = 0; memberIndex < members->array_value.size();
                 ++memberIndex) {
                const std::string memberContext =
                    context + ".assets[" + std::to_string(memberIndex) + "]";
                const auto member = ParseGuid(members->array_value[memberIndex].string_value);
                if (!members->array_value[memberIndex].IsString() || !member.has_value()) {
                    return GSetError(error, memberContext + " must be a GUID string");
                }
                group.assets.push_back(members->array_value[memberIndex].string_value);
            }
            const auto duplicate =
                std::find_if(catalog.groups.begin(), catalog.groups.end(),
                             [&](const AssetCatalogService::Impl::Group& existing) {
                                 return existing.name == group.name;
                             });
            if (duplicate != catalog.groups.end()) {
                return GSetError(error, context + ".name is duplicated");
            }
            catalog.groups.push_back(std::move(group));
        }
    }

    if (const parcel::assets::JsonValue* meshes = root.Find("meshLods"); meshes != nullptr) {
        if (!meshes->IsObject()) {
            return GSetError(error, "asset catalog meshLods must be an object");
        }
        for (const auto& [key, value] : meshes->object_value) {
            const auto guid = ParseGuid(key);
            if (!guid.has_value()) {
                return GSetError(error, "meshLods contains an invalid GUID: " + key);
            }
            if (!value.IsArray()) {
                return GSetError(error, "meshLods[" + key + "] must be an array");
            }
            AssetCatalogService::Impl::MeshLod mesh;
            mesh.guid = *guid;
            for (std::size_t index = 0; index < value.array_value.size(); ++index) {
                const parcel::assets::JsonValue& entry = value.array_value[index];
                const std::string context = "meshLods[" + key + "][" + std::to_string(index) + "]";
                if (!entry.IsObject()) {
                    return GSetError(error, context + " must be an object");
                }
                const parcel::assets::JsonValue* lod = entry.Find("lod");
                const parcel::assets::JsonValue* distance = entry.Find("maxDistance");
                std::uint32_t lodValue = 0;
                float distanceValue = 0.0F;
                if (lod == nullptr || !ReadU32(*lod, context + ".lod", lodValue, error) ||
                    distance == nullptr ||
                    !ReadFloat(*distance, context + ".maxDistance", distanceValue, error)) {
                    return false;
                }
                if (distanceValue < 0.0F) {
                    return GSetError(error, context + ".maxDistance must not be negative");
                }
                mesh.lods.emplace_back(lodValue, distanceValue);
            }
            catalog.meshLods.push_back(std::move(mesh));
        }
    }
    return true;
}

#endif

AssetCatalogService::AssetCatalogService() : impl_(std::make_unique<Impl>()) {}
AssetCatalogService::~AssetCatalogService() = default;

bool AssetCatalogService::load(AssetService& assets, const std::string_view catalogPath,
                               std::string* error) {
    (void)assets;
    if (catalogPath.empty()) {
        return GSetError(error, "asset catalog path is empty");
    }
#if defined(HBN_HAS_PARCEL)
    const std::filesystem::path path(
        std::u8string(reinterpret_cast<const char8_t*>(catalogPath.data()), catalogPath.size()));
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return GSetError(error, "cannot open asset catalog: " + std::string(catalogPath));
    }
    const std::string text((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
    auto parsed = std::make_unique<Impl>();
    parsed->path = std::string(catalogPath);
    if (!ParseCatalogJson(text, catalogPath, *parsed, error)) {
        return false;
    }
    impl_ = std::move(parsed);
    return true;
#else
    return GSetError(error, "asset catalog requires the Parcel JSON backend");
#endif
}

bool AssetCatalogService::reload(std::string* error) {
    if (impl_->path.empty()) {
        return GSetError(error, "asset catalog has not been loaded");
    }
    AssetService assets;
    return load(assets, impl_->path, error);
}

const AssetVariantSet* AssetCatalogService::find(const AssetGuid logical) const noexcept {
    const auto found =
        std::find_if(impl_->assets.begin(), impl_->assets.end(),
                     [&](const AssetVariantSet& set) { return set.logical == logical; });
    return found == impl_->assets.end() ? nullptr : &*found;
}

std::span<const AssetVariantSet> AssetCatalogService::assets() const noexcept {
    return impl_->assets;
}

std::vector<std::string> AssetCatalogService::groupNames() const {
    std::vector<std::string> names;
    names.reserve(impl_->groups.size());
    for (const Impl::Group& group : impl_->groups) {
        names.push_back(group.name);
    }
    return names;
}

bool AssetCatalogService::hasVariant(const AssetGuid logical,
                                     const std::string_view variant) const noexcept {
    const AssetVariantSet* set = find(logical);
    if (set == nullptr) {
        return false;
    }
    return std::any_of(set->variants.begin(), set->variants.end(),
                       [&](const AssetVariantEntry& entry) { return entry.name == variant; });
}

std::optional<AssetVariantEntry>
AssetCatalogService::resolve(const AssetGuid logical, const std::string_view variant) const {
    const AssetVariantSet* set = find(logical);
    if (set == nullptr) {
        return std::nullopt;
    }
    const auto found =
        std::find_if(set->variants.begin(), set->variants.end(),
                     [&](const AssetVariantEntry& entry) { return entry.name == variant; });
    if (found != set->variants.end()) {
        return *found;
    }
    const auto fallback =
        std::find_if(set->variants.begin(), set->variants.end(),
                     [](const AssetVariantEntry& entry) { return entry.name == "default"; });
    return fallback == set->variants.end() ? std::nullopt : std::optional(*fallback);
}

std::vector<std::string> AssetCatalogService::variantNames(const AssetGuid logical) const {
    std::vector<std::string> names;
    const AssetVariantSet* set = find(logical);
    if (set == nullptr) {
        return names;
    }
    names.reserve(set->variants.size());
    for (const AssetVariantEntry& entry : set->variants) {
        names.push_back(entry.name);
    }
    return names;
}

std::span<const std::string> AssetCatalogService::groupAssets(const std::string_view group) const {
    const auto found =
        std::find_if(impl_->groups.begin(), impl_->groups.end(),
                     [&](const Impl::Group& candidate) { return candidate.name == group; });
    return found == impl_->groups.end() ? std::span<const std::string>{}
                                        : std::span<const std::string>(found->assets);
}

std::optional<float> AssetCatalogService::lodDistance(const AssetGuid mesh,
                                                      const std::uint32_t lod) const {
    const auto found =
        std::find_if(impl_->meshLods.begin(), impl_->meshLods.end(),
                     [&](const Impl::MeshLod& candidate) { return candidate.guid == mesh; });
    if (found == impl_->meshLods.end()) {
        return std::nullopt;
    }
    const auto distance = std::find_if(
        found->lods.begin(), found->lods.end(),
        [&](const std::pair<std::uint32_t, float>& candidate) { return candidate.first == lod; });
    return distance == found->lods.end() ? std::nullopt : std::optional<float>(distance->second);
}

struct AssetVariantService::Impl {
    AssetService* assets = nullptr;
    RenderAssetRegistry* registry = nullptr;
    AssetCatalogService* catalog = nullptr;
    bool initialized = false;
    std::vector<StateEntry> states;

    StateEntry* find(const AssetGuid logical) noexcept {
        const auto found = std::find_if(states.begin(), states.end(), [&](const StateEntry& entry) {
            return entry.logical == logical;
        });
        return found == states.end() ? nullptr : &*found;
    }
    const StateEntry* find(const AssetGuid logical) const noexcept {
        const auto found = std::find_if(states.begin(), states.end(), [&](const StateEntry& entry) {
            return entry.logical == logical;
        });
        return found == states.end() ? nullptr : &*found;
    }
    void release(const AssetHandle handle) noexcept {
        if (assets != nullptr && handle.valid()) {
            assets->release(handle);
        }
    }
    void releasePending(StateEntry& state) {
        if (registry != nullptr && state.hasPending) {
            (void)registry->cancelPending(state.pendingPhysical);
        }
        release(state.pending);
        state.pending = {};
        state.pendingPhysical = {};
        state.pendingKind = AssetKind::Raw;
        state.hasPending = false;
    }
    bool failPending(StateEntry& state, std::string message) {
        releasePending(state);
        state.status.state = VariantLoadState::Failed;
        state.status.error = std::move(message);
        return false;
    }
};

AssetVariantService::AssetVariantService() : impl_(std::make_unique<Impl>()) {}
AssetVariantService::~AssetVariantService() { shutdown(); }

bool AssetVariantService::initialize(AssetService& assets, RenderAssetRegistry& registry,
                                     AssetCatalogService& catalog, std::string* error) {
    if (impl_->initialized) {
        shutdown();
    }
    if (error != nullptr) {
        error->clear();
    }
    impl_->assets = &assets;
    impl_->registry = &registry;
    impl_->catalog = &catalog;
    impl_->initialized = true;
    registry.setVariantResolver([this](const AssetGuid logical) {
        const StateEntry* state = impl_->find(logical);
        return state != nullptr && state->activePhysical.valid() ? state->activePhysical : logical;
    });
    return true;
}

void AssetVariantService::update(const double budgetMs) {
    if (!impl_->initialized || impl_->assets == nullptr || impl_->registry == nullptr) {
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    for (StateEntry& state : impl_->states) {
        if (budgetMs > 0.0) {
            const auto elapsed =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                    .count();
            if (elapsed >= budgetMs) {
                break;
            }
        }
        if (!state.hasPending) {
            continue;
        }
        const AssetState assetState = impl_->assets->state(state.pending);
        if (assetState == AssetState::Invalid || assetState == AssetState::Failed) {
            impl_->failPending(state, "asset variant failed to load");
            continue;
        }
        if (assetState != AssetState::Ready) {
            continue;
        }

        std::string localError;
        bool registered = false;
        switch (state.pendingKind) {
        case AssetKind::Mesh:
            registered = impl_->registry->addMesh(*impl_->assets, state.pending, {}, &localError);
            break;
        case AssetKind::Texture:
            registered = impl_->registry->addTexture(*impl_->assets, state.pending, &localError);
            break;
        case AssetKind::Material:
            registered =
                impl_->registry->addMaterialAsync(*impl_->assets, state.pending, 0, &localError);
            if (registered) {
                (void)impl_->registry->update(&localError);
                registered = impl_->registry->materialIndex(state.pendingPhysical).has_value();
            }
            break;
        case AssetKind::Sprite:
            registered =
                impl_->registry->addSpriteAsync(*impl_->assets, state.pending, 0, &localError);
            if (registered) {
                (void)impl_->registry->update(&localError);
                registered = impl_->registry->sprite(state.pendingPhysical) != nullptr;
            }
            break;
        case AssetKind::Raw:
        default:
            localError = "asset variant kind is not supported";
            break;
        }
        if (!registered) {
            if (!impl_->registry->hasPending(state.pendingPhysical)) {
                impl_->failPending(state, localError.empty()
                                              ? "asset variant could not be registered"
                                              : std::move(localError));
            }
            continue;
        }

        const AssetHandle previous = state.activeHandle;
        state.active = state.status.variant;
        state.activePhysical = state.pendingPhysical;
        state.activeHandle = state.pending;
        state.pending = {};
        state.pendingPhysical = {};
        state.pendingKind = AssetKind::Raw;
        state.hasPending = false;
        state.status.state = VariantLoadState::Ready;
        state.status.error.clear();
        if (previous.valid() && (previous.generation != state.activeHandle.generation ||
                                 previous.packageSlot != state.activeHandle.packageSlot)) {
            impl_->assets->release(previous);
        }
        impl_->registry->bumpRevision();
    }
}

bool AssetVariantService::setVariant(const AssetGuid logical, const std::string_view variant,
                                     std::string* error) {
    if (!impl_->initialized || impl_->assets == nullptr || impl_->catalog == nullptr ||
        impl_->registry == nullptr) {
        return GSetError(error, "asset variant service is not initialized");
    }
    const auto resolved = impl_->catalog->resolve(logical, variant);
    StateEntry* state = impl_->find(logical);
    if (state == nullptr) {
        state = &impl_->states.emplace_back();
        state->logical = logical;
    }
    impl_->releasePending(*state);
    if (!resolved.has_value()) {
        state->status.variant = std::string(variant);
        state->status.state = VariantLoadState::Failed;
        state->status.error = "asset is not present in the catalog";
        return GSetError(error, state->status.error);
    }

    state->status.variant = resolved->name;
    state->status.state = VariantLoadState::Failed;
    const std::optional<AssetInfo> info = impl_->assets->findByGuid(resolved->guid);
    const std::optional<AssetInfo> byAddress =
        info.has_value() ? info : impl_->assets->find(resolved->address);
    if (!byAddress.has_value()) {
        state->status.error = "asset variant is not present in the manifest";
        return GSetError(error, state->status.error);
    }
    const std::optional<AssetKind> kind = KindFromType(byAddress->type);
    if (!kind.has_value()) {
        state->status.error = "asset variant type is not supported: " + byAddress->type;
        return GSetError(error, state->status.error);
    }

    const AssetHandle handle = impl_->assets->load(resolved->address, *kind);
    if (!handle.valid()) {
        state->status.error = "asset variant could not be loaded: " + resolved->address;
        return GSetError(error, state->status.error);
    }
    state->pending = handle;
    state->pendingPhysical = resolved->guid;
    state->pendingKind = *kind;
    state->hasPending = true;
    state->status.variant = resolved->name;
    state->status.state = VariantLoadState::Loading;
    state->status.error.clear();
    return true;
}

bool AssetVariantService::setGroupVariant(const std::string_view group,
                                          const std::string_view variant, std::string* error) {
    if (!impl_->initialized || impl_->catalog == nullptr) {
        return GSetError(error, "asset variant service is not initialized");
    }
    const std::span<const std::string> members = impl_->catalog->groupAssets(group);
    if (members.empty()) {
        return GSetError(error, "asset variant group is not present: " + std::string(group));
    }
    for (const std::string& member : members) {
        const auto guid = ParseGuid(member);
        if (!guid.has_value()) {
            return GSetError(error, "asset variant group contains an invalid GUID");
        }
        if (!setVariant(*guid, variant, error)) {
            return false;
        }
    }
    return true;
}

std::string AssetVariantService::activeVariant(const AssetGuid logical) const {
    const StateEntry* state = impl_->find(logical);
    return state == nullptr ? std::string{} : state->active;
}

VariantStatus AssetVariantService::status(const AssetGuid logical) const {
    const StateEntry* state = impl_->find(logical);
    return state == nullptr ? VariantStatus{} : state->status;
}

void AssetVariantService::releaseUnused() {
    for (StateEntry& state : impl_->states) {
        if (!state.hasPending) {
            continue;
        }
        impl_->releasePending(state);
        if (state.activePhysical.valid()) {
            state.status.variant = state.active;
            state.status.state = VariantLoadState::Ready;
            state.status.error.clear();
        } else {
            state.active.clear();
            state.status = {};
        }
    }
}

void AssetVariantService::shutdown() {
    for (StateEntry& state : impl_->states) {
        impl_->releasePending(state);
        impl_->release(state.activeHandle);
        state.activeHandle = {};
    }
    impl_->states.clear();
    if (impl_->registry != nullptr) {
        impl_->registry->setVariantResolver({});
    }
    impl_->assets = nullptr;
    impl_->registry = nullptr;
    impl_->catalog = nullptr;
    impl_->initialized = false;
}

} // namespace hbn::asset
