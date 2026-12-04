#include <hbn/session/runtime.hpp>

#include <hbn/app/frame_loop.hpp>
#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#if defined(HBN_SESSION_HAS_LOCALIZATION)
#include <hbn/app/localization_runtime.hpp>
#include <hbn/asset/language_pack.hpp>
#include <hbn/l10n/localization.hpp>
#endif
#include <hbn/input/input.hpp>
#if defined(HBN_SESSION_HAS_AI)
#include <hbn/ai/ai.hpp>
#endif
#if defined(HBN_SESSION_HAS_AUDIO)
#include <hbn/audio/audio.hpp>
#endif
#if defined(HBN_SESSION_HAS_NAV)
#include <hbn/nav/nav.hpp>
#include <hbn/scene/ai_components.hpp>
#endif
#if defined(HBN_SESSION_HAS_STREAMING)
#include <hbn/streaming/world_runtime.hpp>
#endif
#if defined(HBN_SESSION_HAS_TIMELINE)
#include <hbn/scene/timeline_config.hpp>
#include <hbn/timeline/timeline.hpp>
#endif
#if defined(HBN_SESSION_HAS_UI)
#include <hbn/ui/ui_service.hpp>
#endif
#if defined(HBN_SESSION_HAS_VFX)
#include <hbn/vfx/vfx.hpp>
#endif
#if defined(HBN_SESSION_HAS_VEGETATION)
#include <hbn/vegetation/vegetation_runtime.hpp>
#endif
#if defined(HBN_SESSION_HAS_TERRAIN)
#include <hbn/terrain/terrain_height_sampler.hpp>
#include <hbn/terrain/terrain_loader.hpp>
#endif
#if defined(HBN_SESSION_HAS_WATER)
#include <hbn/water/water_runtime.hpp>
#endif
#include <hbn/core/ids.hpp>
#include <hbn/core/log.hpp>
#include <hbn/physics/physics.hpp>
#include <hbn/platform/file_system.hpp>
#if defined(HBN_SESSION_HAS_PHYSICS2D)
#include <hbn/physics2d/physics2d.hpp>
#endif
#if defined(HBN_SESSION_HAS_SECONDARY)
#include <hbn/scene/components.hpp>
#include <hbn/secondary/cloth_asset.hpp>
#include <hbn/secondary/soft_body_system.hpp>
#endif
#include <hbn/render/dynamic_mesh_sink.hpp>
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/render_submit.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/animatable_properties.hpp>
#include <hbn/scene/animator.hpp>
#include <hbn/scene/camera_pipeline.hpp>
#include <hbn/scene/planar_light_resolve.hpp>
#include <hbn/scene/render_sync.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/scene/sprite_resolve.hpp>
#include <hbn/script_csharp/script_service.hpp>
#include <hbn/script_csharp/script_system.hpp>
#include <hbn/session/script_runtime_bindings.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <span>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hbn::session {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

bool screenshotComplete(const std::filesystem::path& path) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error || size == 0) {
        return false;
    }
    if (path.extension() != ".png" || size < 12) {
        return true;
    }

    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    stream.seekg(-12, std::ios::end);
    char tail[12] = {};
    stream.read(tail, sizeof(tail));
    if (stream.gcount() != static_cast<std::streamsize>(sizeof(tail))) {
        return false;
    }
    for (std::size_t index = 0; index + 4 <= sizeof(tail); ++index) {
        if (tail[index] == 'I' && tail[index + 1] == 'E' && tail[index + 2] == 'N' &&
            tail[index + 3] == 'D') {
            return true;
        }
    }
    return false;
}

void clearError(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

std::filesystem::path resolvePath(const std::string& root, const std::string& value) {
    std::filesystem::path path(value);
    if (path.is_relative() && !root.empty()) {
        path = std::filesystem::path(root) / path;
    }
    return path;
}

bool readFile(const std::filesystem::path& path, std::vector<std::byte>& out, std::string* error) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        setError(error, "failed to open file: " + path.string());
        return false;
    }

    const std::streamoff size = file.tellg();
    if (size < 0) {
        setError(error, "failed to read file size: " + path.string());
        return false;
    }
    out.resize(static_cast<std::size_t>(size));
    file.seekg(0, std::ios::beg);
    if (!out.empty()) {
        file.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
        if (!file) {
            setError(error, "failed to read file: " + path.string());
            return false;
        }
    }
    return true;
}

#if defined(HBN_SESSION_HAS_LOCALIZATION)
bool readTextFile(const std::filesystem::path& path, std::string& out, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        setError(error, "failed to open file: " + path.string());
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (!file.eof() && file.fail()) {
        setError(error, "failed to read file: " + path.string());
        return false;
    }
    return true;
}

std::string readLanguageSetting(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file) {
        return {};
    }
    std::string line;
    while (std::getline(file, line)) {
        const std::size_t begin = line.find_first_not_of(" \t\r\n");
        if (begin == std::string::npos) {
            continue;
        }
        if (line.compare(begin, 9, "language=") != 0) {
            continue;
        }
        const std::size_t valueBegin = line.find_first_not_of(" \t\r\n", begin + 9);
        if (valueBegin == std::string::npos) {
            return {};
        }
        const std::size_t valueEnd = line.find_last_not_of(" \t\r\n");
        return line.substr(valueBegin, valueEnd - valueBegin + 1);
    }
    return {};
}

bool writeLanguageSetting(const std::filesystem::path& path, std::string_view locale,
                          std::string* error) {
    if (path.empty()) {
        return true;
    }
    std::error_code fsError;
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path(), fsError);
        if (fsError) {
            setError(error, "failed to create language settings directory: " + fsError.message());
            return false;
        }
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        setError(error, "failed to open language settings: " + path.string());
        return false;
    }
    file << "language=" << locale << '\n';
    if (!file) {
        setError(error, "failed to write language settings: " + path.string());
        return false;
    }
    return true;
}
#endif

bool readRawAsset(hbn::asset::AssetService* assets, std::string_view location,
                  std::vector<std::uint8_t>& out, std::string* error) {
    if (assets == nullptr || location.empty()) {
        return false;
    }
    std::unique_ptr<hbn::asset::RawAssetReader> reader = assets->openRaw(location, error);
    if (reader == nullptr || !reader->valid()) {
        return false;
    }
    const std::uint64_t size = reader->size();
    if (size == 0 || size > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        setError(error, "input action asset is empty or too large");
        return false;
    }
    out.resize(static_cast<std::size_t>(size));
    if (!reader->read(0, std::span<std::byte>(reinterpret_cast<std::byte*>(out.data()), out.size()),
                      error)) {
        out.clear();
        return false;
    }
    return true;
}

hbn::InputConfig makeInputConfig(const RuntimeConfig& config, hbn::asset::AssetService* assets) {
    hbn::InputConfig input;
    input.actionAssetPath = config.inputAsset;
    input.bindingOverridesPath = config.inputOverrides;
    input.enableInHeadless = config.headless;
    if (assets != nullptr && !config.inputAsset.empty()) {
        std::vector<std::uint8_t> bytes;
        std::string rawError;
        if (readRawAsset(assets, config.inputAsset, bytes, &rawError)) {
            input.actionAssetBytes = std::move(bytes);
        }
    }
    return input;
}

hbn::script::ScriptInputState toScriptInputState(const hbn::InputSnapshot& snapshot) {
    hbn::script::ScriptInputState state;
    state.available = snapshot.available;
    state.moveX = snapshot.move.x;
    state.moveY = snapshot.move.y;
    state.jumpPressed = snapshot.jumpPressed;
    state.jumpHeld = snapshot.jumpHeld;
    state.jumpReleased = snapshot.jumpReleased;
    state.firePressed = snapshot.firePressed;
    state.fireHeld = snapshot.fireHeld;
    state.fireReleased = snapshot.fireReleased;
    state.frame = snapshot.frame;
    return state;
}

bool hasRenderer() noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    return true;
#else
    return false;
#endif
}

} // namespace

struct RuntimeSystems::Impl {
    struct PendingAsset {
        hbn::asset::AssetHandle handle{};
        hbn::asset::AssetKind kind = hbn::asset::AssetKind::Raw;
        bool submitted = false;
    };

    RuntimeConfig config;
    hbn::World* world = nullptr;
    hbn::asset::AssetService* assets = nullptr;
    hbn::render::RenderDevice* device = nullptr;
    std::unique_ptr<hbn::render::RenderDevice> ownedDevice;
    std::unique_ptr<hbn::render::EcsBridge> renderBridge;
    std::unique_ptr<hbn::render::RenderSubmitSystem> renderSubmit;
    hbn::asset::RenderAssetRegistry renderAssets;
#if defined(HBN_SESSION_HAS_AUDIO)
    std::unique_ptr<hbn::audio::AudioService> audioService;
    std::unique_ptr<hbn::audio::AudioSystem> audioSystem;
#endif
#if defined(HBN_SESSION_HAS_TIMELINE)
    std::unique_ptr<hbn::AnimatablePropertyRegistry> propertyRegistry;
    std::unique_ptr<hbn::timeline::TimelineService> timelineService;
    std::unique_ptr<hbn::timeline::TimelineSystem> timelineSystem;
#endif
#if defined(HBN_SESSION_HAS_UI)
    std::unique_ptr<hbn::ui::UiService> uiService;
#endif
#if defined(HBN_SESSION_HAS_LOCALIZATION)
    std::unique_ptr<hbn::l10n::LocalizationService> localizationText;
    std::unique_ptr<hbn::app::LocalizationRuntime> localizationRuntime;
    std::filesystem::path languageSettingsPath;
#endif
#if defined(HBN_SESSION_HAS_VFX)
    std::unique_ptr<hbn::vfx::VfxSystem> vfxSystem;
#endif
#if defined(HBN_SESSION_HAS_NAV)
    std::unique_ptr<hbn::nav::NavMeshService> navMesh;
    std::unique_ptr<hbn::nav::NavAgentSystem> navAgents;
#endif
#if defined(HBN_SESSION_HAS_AI)
    std::unique_ptr<hbn::ai::BehaviorTreeService> behaviorTrees;
#endif
#if defined(HBN_SESSION_HAS_STREAMING)
    std::unique_ptr<hbn::streaming::WorldRuntime> worldRuntime;
#endif
#if defined(HBN_SESSION_HAS_VEGETATION)
    std::unique_ptr<hbn::vegetation::VegetationRuntime> vegetation;
#endif
#if defined(HBN_SESSION_HAS_WATER)
    std::unique_ptr<hbn::water::WaterRuntime> water;
#endif
#if defined(HBN_SESSION_HAS_TERRAIN)
    hbn::terrain::TerrainHeightSampler terrainHeight;
#endif
    std::unique_ptr<hbn::physics::PhysicsWorld> physics;
#if defined(HBN_SESSION_HAS_SECONDARY)
    struct RenderedSoftBody {
        std::uint64_t handle = 0;
        std::uint64_t lastSeen = 0;
    };
    std::unique_ptr<hbn::secondary::SoftBodySystem> softBodySystem;
    std::unordered_map<hbn::PersistentId, RenderedSoftBody, hbn::PersistentIdHash>
        renderedSoftBodies;
    std::vector<hbn::Vec3> interpolatedPositions;
    std::vector<hbn::Vec3> interpolatedNormals;
    std::uint64_t secondaryFrame = 0;
#endif
#if defined(HBN_SESSION_HAS_PHYSICS2D)
    std::unique_ptr<hbn::physics2d::Physics2DWorld> physics2d;
#endif
    std::unique_ptr<hbn::scene::AnimatorSystem> animator;
    std::unique_ptr<hbn::scene::SceneResolveSystem> resolver;
    std::unique_ptr<hbn::scene::SpriteResolveSystem> spriteResolver;
    std::unique_ptr<hbn::scene::PlanarLightResolveSystem> planarLightResolver;
    std::unique_ptr<hbn::scene::CameraPipeline> camera;
    std::unique_ptr<hbn::scene::LightSyncSystem> lightSync;
    std::unique_ptr<hbn::script::ScriptService> scripts;
    hbn::script::ScriptService* externalScripts = nullptr;
    std::unique_ptr<hbn::script::ScriptUpdateSystem> scriptSystem;
    hbn::script::ScriptSystemHandles scriptHandles;
    std::vector<PendingAsset> pendingAssets;
    std::vector<hbn::asset::AssetGuid> materialGuids;
    std::vector<std::uint64_t> systemIds;
    std::string lastError;
    std::string currentScene;
    bool attached = false;
    bool sceneLoaded = false;
    bool assetsQueued = false;

    void removeSystems() {
        if (world == nullptr) {
            systemIds.clear();
            return;
        }
        for (const std::uint64_t id : systemIds) {
            if (id != 0) {
                world->scheduler().remove(id);
            }
        }
        systemIds.clear();
    }

    void shutdown() {
        if (world != nullptr && scriptSystem != nullptr) {
            hbn::script::detachScriptSystems(*world, scriptHandles);
        }
        scriptHandles = {};
        scriptSystem.reset();
        if (scripts != nullptr) {
            scripts->shutdown();
            scripts.reset();
        }
        externalScripts = nullptr;
        removeSystems();
#if defined(HBN_SESSION_HAS_VEGETATION)
        if (vegetation != nullptr && world != nullptr) {
            vegetation->shutdown(*world);
            vegetation.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_WATER)
        if (water != nullptr && world != nullptr) {
            water->shutdown(*world);
            water.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_TERRAIN)
        terrainHeight.clear();
#endif
#if defined(HBN_SESSION_HAS_STREAMING)
        if (worldRuntime != nullptr) {
            if (world != nullptr) {
                std::string streamingError;
                worldRuntime->shutdown(*world, &streamingError);
            }
            worldRuntime.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_AI)
        if (behaviorTrees != nullptr) {
            behaviorTrees->shutdown();
            behaviorTrees.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_NAV)
        if (navAgents != nullptr) {
            navAgents->reset();
            navAgents.reset();
        }
        navMesh.reset();
#endif
#if defined(HBN_SESSION_HAS_VFX)
        if (vfxSystem != nullptr) {
            vfxSystem->reset();
            vfxSystem.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_LOCALIZATION)
        localizationRuntime.reset();
#if defined(HBN_SESSION_HAS_UI)
        if (uiService != nullptr) {
            uiService->detachLocalization();
        }
#endif
        localizationText.reset();
        languageSettingsPath.clear();
#endif
#if defined(HBN_SESSION_HAS_UI)
        if (uiService != nullptr) {
            uiService->detachRenderDevice();
            uiService->shutdown();
            uiService.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_AUDIO)
        if (audioSystem != nullptr) {
            audioSystem->reset();
            audioSystem.reset();
        }
        if (audioService != nullptr) {
            audioService->shutdown();
            audioService.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_TIMELINE)
        timelineSystem.reset();
        if (timelineService != nullptr) {
            timelineService->reset();
            timelineService.reset();
        }
        propertyRegistry.reset();
#endif
        if (animator != nullptr) {
            animator->reset();
            animator.reset();
        }
        if (planarLightResolver != nullptr) {
            planarLightResolver->reset();
            planarLightResolver.reset();
        }
        if (spriteResolver != nullptr) {
            spriteResolver->reset();
            spriteResolver.reset();
        }
        if (resolver != nullptr) {
            resolver->reset();
            resolver.reset();
        }
        if (camera != nullptr) {
            camera->reset();
            camera.reset();
        }
        if (lightSync != nullptr) {
            lightSync->reset();
            lightSync.reset();
        }
#if defined(HBN_SESSION_HAS_SECONDARY)
        releaseSecondaryMeshes();
        if (softBodySystem != nullptr) {
            softBodySystem->reset();
            softBodySystem.reset();
        }
#endif
        if (physics != nullptr) {
            physics->shutdown();
            physics.reset();
        }
#if defined(HBN_SESSION_HAS_PHYSICS2D)
        if (physics2d != nullptr) {
            physics2d->shutdown();
            physics2d.reset();
        }
#endif
        renderSubmit.reset();
        if (ownedDevice != nullptr) {
            ownedDevice->setDrawSource(nullptr);
        }
        if (renderBridge != nullptr) {
            renderBridge->shutdown();
            renderBridge.reset();
        }
        if (ownedDevice != nullptr) {
            ownedDevice->shutdown();
            ownedDevice.reset();
        }
        if (assets != nullptr) {
            for (const PendingAsset& pending : pendingAssets) {
                if (pending.handle.valid()) {
                    assets->release(pending.handle);
                }
            }
        }
        device = nullptr;
        assets = nullptr;
        world = nullptr;
        pendingAssets.clear();
        materialGuids.clear();
        renderAssets.clear();
        lastError.clear();
        attached = false;
        sceneLoaded = false;
        assetsQueued = false;
    }

#if defined(HBN_SESSION_HAS_LOCALIZATION)
    bool initializeLocalization(std::string* error) {
        if (!config.enableLocalization) {
            return true;
        }

        const std::filesystem::path projectRoot(config.projectRoot);
        const std::filesystem::path contentRoot =
            config.assetsRoot.empty() ? projectRoot : std::filesystem::path(config.assetsRoot);
        const std::filesystem::path packageRoot =
            contentRoot.filename() == "assets" ? contentRoot.parent_path() : contentRoot;
        const std::filesystem::path configRoot = projectRoot.empty() ? packageRoot : projectRoot;
        std::string defaultLocale = config.defaultLocale;
        if (defaultLocale.empty()) {
            std::ifstream packageFile(packageRoot / "package.json", std::ios::binary);
            if (packageFile) {
                const std::string json{std::istreambuf_iterator<char>(packageFile),
                                       std::istreambuf_iterator<char>()};
                std::string parsedLocale;
                std::string packageError;
                if (hbn::l10n::parsePackageDefaultLocale(json, parsedLocale, &packageError)) {
                    defaultLocale = std::move(parsedLocale);
                } else {
                    HBN_LOG_WARN("session") << "invalid package locale metadata: " << packageError;
                }
            }
        }
        if (defaultLocale.empty()) {
            defaultLocale = std::string(hbn::l10n::kDefaultLocale);
        }
        const std::filesystem::path languagesRoot =
            config.languagesRoot.empty() ? packageRoot / "languages"
                                         : resolvePath(configRoot.string(), config.languagesRoot);
        const std::filesystem::path tablePath =
            config.languageTable.empty() ? packageRoot / "l10n.json"
                                         : resolvePath(configRoot.string(), config.languageTable);
        if (!config.languageSettings.empty()) {
            languageSettingsPath = resolvePath(configRoot.string(), config.languageSettings);
        }

        localizationText = std::make_unique<hbn::l10n::LocalizationService>();

        hbn::asset::LanguagePackScanResult scan;
        if (assets != nullptr && assets->initialized() && !languagesRoot.empty()) {
            const std::array<hbn::asset::LanguagePackRoot, 1> roots{
                {languagesRoot.string(), hbn::asset::LanguagePackSource::UserData}};
            scan = hbn::asset::scanLanguagePacks(roots);
        }

        hbn::l10n::Catalog catalog;
        catalog.defaultLocale = defaultLocale;
        catalog.locales.push_back(hbn::l10n::LocaleInfo{defaultLocale, defaultLocale, {}, {}});
        for (const hbn::asset::LanguagePackInfo& info : scan.installed) {
            if (info.locale == defaultLocale) {
                continue;
            }
            hbn::l10n::LocaleInfo locale;
            locale.tag = info.locale;
            locale.name = info.name.empty() ? info.locale : info.name;
            locale.fonts = info.fonts;
            if (!info.fallback.empty() && info.fallback != info.locale) {
                locale.fallbacks.push_back(info.fallback);
            } else if (defaultLocale != info.locale) {
                locale.fallbacks.push_back(defaultLocale);
            }
            catalog.locales.push_back(std::move(locale));
        }
        std::string catalogError;
        if (!localizationText->loadCatalog(hbn::l10n::serializeCatalog(catalog), &catalogError)) {
            localizationText.reset();
            setError(error, "invalid localization catalog: " + catalogError);
            return false;
        }

        std::error_code fsError;
        if (std::filesystem::is_regular_file(tablePath, fsError)) {
            std::string json;
            std::string tableError;
            if (!readTextFile(tablePath, json, &tableError) ||
                !localizationText->loadTable(defaultLocale, json, &tableError)) {
                localizationText.reset();
                setError(error, "invalid default localization table: " + tableError);
                return false;
            }
        } else if (!config.languageTable.empty()) {
            localizationText.reset();
            setError(error, "default localization table not found: " + tablePath.string());
            return false;
        }

        hbn::app::LocaleSwitchCallbacks callbacks;
        callbacks.reloadUi = [this](std::string* reloadError) {
#if defined(HBN_SESSION_HAS_UI)
            if (uiService != nullptr) {
                return uiService->reloadDocuments(reloadError);
            }
#endif
            (void)reloadError;
            return true;
        };
        callbacks.reloadTimeline = [this](std::string* reloadError) {
#if defined(HBN_SESSION_HAS_TIMELINE)
            if (timelineService != nullptr && assets != nullptr && world != nullptr) {
                return timelineService->handleLocaleChanged(*world, *assets, {}, reloadError);
            }
#endif
            (void)reloadError;
            return true;
        };
        callbacks.onLocaleChanged = [this] {
#if defined(HBN_SESSION_HAS_AUDIO)
            if (audioSystem != nullptr) {
                audioSystem->handleLocaleChanged();
            }
#endif
        };

        if (assets != nullptr && assets->initialized()) {
            localizationRuntime = std::make_unique<hbn::app::LocalizationRuntime>();
            if (!localizationRuntime->initialize(*assets, *localizationText, std::move(callbacks),
                                                 error)) {
                localizationRuntime.reset();
                localizationText.reset();
                return false;
            }
            hbn::app::LanguagePackInstallSource source;
            source.languagesRoot = languagesRoot.string();
            if (!localizationRuntime->setLanguagePackInstallSource(std::move(source), error)) {
                localizationRuntime.reset();
                localizationText.reset();
                return false;
            }
        }

#if defined(HBN_SESSION_HAS_UI)
        if (uiService != nullptr) {
            if (assets != nullptr && assets->initialized() &&
                !uiService->attachAssetService(*assets)) {
                HBN_LOG_WARN("session") << "UI asset service unavailable";
            }
            if (!uiService->attachLocalization(*localizationText)) {
                HBN_LOG_WARN("session") << "UI localization attach failed";
            }
        }
#endif

        std::string requested = config.language;
        if (requested.empty()) {
            requested = readLanguageSetting(languageSettingsPath);
        }
        if (!requested.empty() && requested != localizationText->locale()) {
            std::string localeError;
            bool applied = false;
            if (localizationRuntime != nullptr) {
                applied = localizationRuntime->setLocale(requested, &localeError);
            } else {
                applied = localizationText->setLocale(requested, &localeError);
            }
            if (!applied) {
                HBN_LOG_WARN("session") << "requested language unavailable: " << localeError;
            }
        }

#if defined(HBN_SESSION_HAS_UI)
        if (uiService != nullptr) {
            uiService->refreshLocalization();
        }
#endif

        if (!languageSettingsPath.empty()) {
            std::string settingsError;
            if (!writeLanguageSetting(languageSettingsPath, localizationText->locale(),
                                      &settingsError)) {
                HBN_LOG_WARN("session") << settingsError;
            }
        }
        return true;
    }

    bool setLocale(const std::string_view tag, std::string* error) {
        if (localizationText == nullptr) {
            setError(error, "localization is not enabled");
            return false;
        }
        std::string localeError;
        bool applied = false;
        if (localizationRuntime != nullptr) {
            applied = localizationRuntime->setLocale(tag, &localeError);
        } else {
            applied = localizationText->setLocale(tag, &localeError);
        }
        if (!applied) {
            setError(error, localeError);
            return false;
        }
        if (!languageSettingsPath.empty()) {
            std::string settingsError;
            if (!writeLanguageSetting(languageSettingsPath, localizationText->locale(),
                                      &settingsError)) {
                HBN_LOG_WARN("session") << settingsError;
            }
        }
        return true;
    }
#endif

    void queueAssets() {
        if (assetsQueued || assets == nullptr || !hasRenderer() ||
            renderAssets.scene() == nullptr) {
            return;
        }
        assetsQueued = true;
        for (const hbn::asset::AssetInfo& info : assets->assets()) {
            hbn::asset::AssetKind kind = hbn::asset::AssetKind::Raw;
            if (info.type == "MaterialAsset") {
                kind = hbn::asset::AssetKind::Material;
            } else if (info.type == "MeshAsset") {
                kind = hbn::asset::AssetKind::Mesh;
            } else {
                continue;
            }
            const hbn::asset::AssetHandle handle = assets->load(info.address, kind);
            if (!handle.valid()) {
                lastError = "failed to queue asset: " + info.address;
                continue;
            }
            pendingAssets.push_back(PendingAsset{handle, kind, false});
        }
    }

    void updateAssets() {
        if (assets == nullptr) {
            return;
        }
        assets->update(2.0);
        if (!hasRenderer() || renderAssets.scene() == nullptr) {
            return;
        }

        std::string assetError;
        if (!renderAssets.update(&assetError)) {
            lastError = assetError;
            return;
        }

        bool materialsComplete = true;
        for (PendingAsset& pending : pendingAssets) {
            if (pending.kind != hbn::asset::AssetKind::Material || pending.submitted) {
                continue;
            }
            const hbn::asset::AssetState state = assets->state(pending.handle);
            if (state == hbn::asset::AssetState::Ready) {
                if (renderAssets.addMaterialAsync(*assets, pending.handle, 0, &assetError)) {
                    materialGuids.push_back(pending.handle.guid);
                } else {
                    lastError = assetError;
                }
                pending.submitted = true;
            } else if (state == hbn::asset::AssetState::Failed ||
                       state == hbn::asset::AssetState::Invalid) {
                lastError = "material asset failed to load";
                pending.submitted = true;
            }
            materialsComplete = materialsComplete && pending.submitted;
        }

        if (!materialsComplete || renderAssets.pendingCount() != 0) {
            return;
        }

        for (PendingAsset& pending : pendingAssets) {
            if (pending.kind != hbn::asset::AssetKind::Mesh || pending.submitted) {
                continue;
            }
            const hbn::asset::AssetState state = assets->state(pending.handle);
            if (state == hbn::asset::AssetState::Ready) {
                if (!renderAssets.addMesh(*assets, pending.handle,
                                          std::span<const hbn::asset::AssetGuid>(materialGuids),
                                          &assetError)) {
                    lastError = assetError;
                }
                pending.submitted = true;
            } else if (state == hbn::asset::AssetState::Failed ||
                       state == hbn::asset::AssetState::Invalid) {
                lastError = "mesh asset failed to load";
                pending.submitted = true;
            }
        }
    }

    void updatePhysics(hbn::World& target, float deltaSeconds) {
        if (physics == nullptr) {
            return;
        }
        std::string physicsError;
        if (!physics->step(target, deltaSeconds, &physicsError) && !physicsError.empty()) {
            lastError = physicsError;
        }
    }

    void updatePhysics2D(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_PHYSICS2D)
        if (physics2d == nullptr) {
            return;
        }
        std::string physics2DError;
        if (!physics2d->step(target, deltaSeconds, &physics2DError) && !physics2DError.empty()) {
            lastError = physics2DError;
        }
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

    void updateAnimation(hbn::World& target, float deltaSeconds) {
        if (animator == nullptr) {
            return;
        }
        if (camera != nullptr) {
            const hbn::camera::CameraFrame& frame = camera->cameraService().frame();
            if (frame.hasCamera) {
                animator->setViewPosition(frame.position);
            }
        }
        std::string animationError;
        if (!animator->update(target, deltaSeconds, &animationError) && !animationError.empty()) {
            lastError = animationError;
        }
        hbn::script::ScriptService* service = scripts != nullptr ? scripts.get() : externalScripts;
        std::vector<hbn::scene::AnimationEvent> events;
        animator->drainEvents(events);
        if (service == nullptr) {
            return;
        }
        for (const hbn::scene::AnimationEvent& event : events) {
            hbn::script::ScriptAnimationEvent scriptEvent;
            scriptEvent.entity = target.persistentId(event.entity).value;
            std::copy(event.clip.bytes.begin(), event.clip.bytes.end(), scriptEvent.clip);
            scriptEvent.nameHash = event.name;
            scriptEvent.normalizedTime = event.normalizedTime;
            scriptEvent.time = event.time;
            scriptEvent.kind = static_cast<std::uint8_t>(event.kind);
            service->enqueueAnimationEvent(scriptEvent);
        }
    }

    void updateTransforms(hbn::World& target) {
        std::string transformError;
        if (!hbn::render::updateLocalToWorld(target.registry(), &transformError) &&
            !transformError.empty()) {
            lastError = transformError;
        }
    }

    void updateScene(hbn::World& target, float deltaSeconds) {
        hbg::render::RenderScene* renderScene = renderAssets.scene();
        if (renderScene == nullptr) {
            return;
        }

        std::string sceneError;
        if (resolver != nullptr && !resolver->update(target, renderAssets, &sceneError) &&
            !sceneError.empty()) {
            lastError = sceneError;
        }
        if (assets != nullptr && spriteResolver != nullptr) {
            sceneError.clear();
            if (!spriteResolver->update(target, *assets, renderAssets, &sceneError) &&
                !sceneError.empty()) {
                lastError = sceneError;
            }
        }
        if (assets != nullptr && planarLightResolver != nullptr) {
            sceneError.clear();
            if (!planarLightResolver->update(target, *assets, renderAssets, &sceneError) &&
                !sceneError.empty()) {
                lastError = sceneError;
            }
        }
        if (lightSync != nullptr) {
            lightSync->setAssetRegistry(&renderAssets);
            sceneError.clear();
            if (!lightSync->update(target, *renderScene, &sceneError) && !sceneError.empty()) {
                lastError = sceneError;
            }
        }
        if (camera != nullptr) {
            sceneError.clear();
            if (!camera->update(target, *renderScene, deltaSeconds, &sceneError) &&
                !sceneError.empty()) {
                lastError = sceneError;
            }
        }
    }

    void updateTimeline(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_TIMELINE)
        if (timelineSystem == nullptr) {
            return;
        }
        std::string timelineError;
        if (!timelineSystem->update(target, deltaSeconds, &timelineError) &&
            !timelineError.empty()) {
            lastError = timelineError;
        }
#if defined(HBN_SESSION_HAS_AUDIO)
        if (audioService != nullptr) {
            for (const hbn::timeline::TimelineAudioEvent& event : timelineService->audioEvents()) {
                audioService->consumeTimelineEvent(event, target);
            }
        }
#endif
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

    void startTimelinePlayers(hbn::World& target) {
#if defined(HBN_SESSION_HAS_TIMELINE)
        if (!config.autoPlayTimelines || timelineService == nullptr) {
            return;
        }
        std::string timelineError;
        if (!timelineService->update(target, 0.0F, &timelineError)) {
            if (!timelineError.empty()) {
                lastError = timelineError;
            }
            return;
        }
        target.commands().flush(target.registry());
        for (const entt::entity entity : target.registry().view<hbn::TimelinePlayerConfig>()) {
            const hbn::PersistentId id = target.persistentId(entity);
            if (id.valid()) {
                timelineService->play(target, id);
            }
        }
#else
        (void)target;
#endif
    }

    void updateAudio(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_AUDIO)
        if (audioService == nullptr) {
            return;
        }
        if (camera != nullptr) {
            const hbn::camera::CameraFrame& frame = camera->cameraService().frame();
            if (frame.hasCamera) {
                audioService->setListener(frame.position, frame.rotation);
            }
        }
        if (audioSystem != nullptr) {
            std::string audioError;
            if (!audioSystem->update(target, deltaSeconds, &audioError) && !audioError.empty()) {
                lastError = audioError;
            }
        }
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

    void updateUi(float deltaSeconds) {
#if defined(HBN_SESSION_HAS_UI)
        if (uiService != nullptr) {
            uiService->update(deltaSeconds);
        }
#else
        (void)deltaSeconds;
#endif
    }

    void updateVfx(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_VFX)
        if (vfxSystem == nullptr || renderAssets.scene() == nullptr) {
            return;
        }
        std::string vfxError;
        const bool updated =
            device != nullptr
                ? vfxSystem->update(target, renderAssets, device, deltaSeconds, &vfxError)
                : vfxSystem->update(target, renderAssets, deltaSeconds, &vfxError);
        if (!updated && !vfxError.empty()) {
            lastError = vfxError;
        }
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

#if defined(HBN_SESSION_HAS_NAV)
    void onNavigationTraversal(const hbn::nav::NavTraversalEvent& event) {
        if (world == nullptr || event.kind != hbn::nav::NavTraversalKind::Door) {
            return;
        }
        const entt::entity entity = world->lookup(event.entity);
        if (entity == entt::null) {
            return;
        }
        const auto* player = world->registry().try_get<hbn::AnimationPlayer>(entity);
        if (player == nullptr || player->clips.empty()) {
            return;
        }
        const std::size_t clipIndex = std::min<std::size_t>(
            static_cast<std::size_t>(std::max(player->clipIndex, 0)), player->clips.size() - 1);
        const hbn::scene::AnimationEvent animationEvent{entity, player->clips[clipIndex],
                                                        hbn::fnv1a64("Door"), 0.0f, player->time};
        world->events().enqueue(animationEvent);
        if (animator != nullptr) {
            animator->enqueueEvent(animationEvent);
        }
    }
#endif

    void updateNav(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_NAV)
        if (navAgents != nullptr) {
            navAgents->update(target, deltaSeconds);
        }
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

    void updateAi(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_AI)
        if (behaviorTrees != nullptr) {
            behaviorTrees->update(target, deltaSeconds);
        }
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

    void updateStreaming(hbn::World& target) {
#if defined(HBN_SESSION_HAS_STREAMING)
        if (worldRuntime == nullptr) {
            return;
        }
        std::string streamingError;
        if (!worldRuntime->update(target, hbn::Vec3{}, &streamingError) &&
            !streamingError.empty()) {
            lastError = streamingError;
        }
#else
        (void)target;
#endif
    }

    void updateVegetation(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_VEGETATION)
        if (vegetation == nullptr) {
            return;
        }
        hbn::Vec3 cameraPosition{};
        if (camera != nullptr) {
            const hbn::camera::CameraFrame& frame = camera->cameraService().frame();
            if (frame.hasCamera) {
                cameraPosition = frame.position;
            }
        }
        std::string vegetationError;
        if (!vegetation->update(target, cameraPosition, deltaSeconds, &vegetationError) &&
            !vegetationError.empty()) {
            lastError = vegetationError;
        }
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

    void updateWater(hbn::World& target) {
#if defined(HBN_SESSION_HAS_WATER)
        if (water == nullptr) {
            return;
        }
        hbn::Vec3 cameraPosition{};
        if (camera != nullptr) {
            const hbn::camera::CameraFrame& frame = camera->cameraService().frame();
            if (frame.hasCamera) {
                cameraPosition = frame.position;
            }
        }
        std::string waterError;
        if (!water->update(target, cameraPosition, &waterError) && !waterError.empty()) {
            lastError = waterError;
        }
#else
        (void)target;
#endif
    }

#if defined(HBN_SESSION_HAS_SECONDARY)
    bool loadSoftBodySource(const hbn::asset::AssetGuid& guid, hbn::secondary::SoftBodySource& out,
                            std::string* error) {
        if (assets == nullptr || !assets->initialized()) {
            setError(error, "soft body source requires an asset service");
            return false;
        }
        if (renderAssets.scene() == nullptr) {
            setError(error, "soft body source requires render assets");
            return false;
        }
        const std::optional<hbn::asset::AssetInfo> info = assets->findByGuid(guid);
        if (!info.has_value() || info->address.empty()) {
            setError(error, "soft body cloth asset is not registered");
            return false;
        }

        hbn::secondary::ClothAsset cloth;
        if (!hbn::secondary::loadClothAsset(*assets, info->address, cloth, error)) {
            return false;
        }
        if (!cloth.valid()) {
            setError(error, "soft body cloth asset is invalid");
            return false;
        }

        std::vector<hbn::asset::ProceduralVertex> vertices;
        std::vector<std::uint32_t> indices;
        if (!renderAssets.copyMesh(cloth.sourceMesh, vertices, indices, error)) {
            return false;
        }
        if (vertices.empty() || indices.empty()) {
            setError(error, "soft body source mesh is empty");
            return false;
        }
        for (const std::uint32_t index : indices) {
            if (index >= vertices.size()) {
                setError(error, "soft body source index is outside the vertex range");
                return false;
            }
        }
        for (const std::uint32_t pinned : cloth.pinnedVertices) {
            if (pinned >= vertices.size()) {
                setError(error, "soft body pinned vertex is outside the source mesh");
                return false;
            }
        }
        for (const hbn::secondary::ClothSkinBinding& skin : cloth.skin) {
            if (skin.vertex >= vertices.size()) {
                setError(error, "soft body skin vertex is outside the source mesh");
                return false;
            }
        }

        out = {};
        out.cloth = std::move(cloth);
        out.vertices.reserve(vertices.size());
        for (const hbn::asset::ProceduralVertex& vertex : vertices) {
            out.vertices.push_back(vertex.position);
        }
        out.indices = std::move(indices);
        return true;
    }

    float fixedAlpha(const float time) const noexcept {
        const double fixed = config.fixedDelta > 0.0 ? config.fixedDelta : 1.0 / 60.0;
        double phase = std::fmod(static_cast<double>(time), fixed);
        if (phase < 0.0) {
            phase += fixed;
        }
        return static_cast<float>(std::clamp(phase / fixed, 0.0, 1.0));
    }

    void releaseSecondaryMeshes() noexcept {
        if (device != nullptr) {
            hbn::render::DynamicMeshSink* sink = device->dynamicMeshSink();
            if (sink != nullptr) {
                for (const auto& [id, mesh] : renderedSoftBodies) {
                    (void)id;
                    if (mesh.handle != 0) {
                        sink->destroy(mesh.handle);
                    }
                }
            }
        }
        renderedSoftBodies.clear();
    }

    void submitSecondaryMeshes(const float time) {
        if (world == nullptr || device == nullptr) {
            return;
        }
        hbn::render::DynamicMeshSink* sink = device->dynamicMeshSink();
        if (sink == nullptr) {
            return;
        }

        ++secondaryFrame;
        const float alpha = fixedAlpha(time);
        entt::registry& registry = world->registry();
        for (const auto [entity, state] : registry.view<const hbn::SoftBodyState>().each()) {
            const hbn::PersistentId id = world->persistentId(entity);
            const auto existing = renderedSoftBodies.find(id);
            if (!id.valid() || !state.valid || state.indices.empty() ||
                !hbn::interpolateSoftBodyState(state, alpha, interpolatedPositions,
                                               interpolatedNormals)) {
                if (existing != renderedSoftBodies.end()) {
                    sink->destroy(existing->second.handle);
                    renderedSoftBodies.erase(existing);
                }
                continue;
            }

            const hbn::SoftBody* body = registry.try_get<hbn::SoftBody>(entity);
            const hbn::MeshRenderer* renderer = registry.try_get<hbn::MeshRenderer>(entity);
            hbn::render::DynamicMeshDesc desc;
            desc.positions = interpolatedPositions;
            desc.normals = interpolatedNormals;
            desc.previousPositions = state.previousPositions;
            desc.indices = state.indices;
            desc.bounds = state.bounds;
            desc.doubleSided = body == nullptr || body->doubleSided;
            if (renderer != nullptr) {
                if (!renderer->materials.empty()) {
                    desc.material = renderer->materials.front();
                }
                desc.castShadows = renderer->castShadows;
                desc.receiveShadows = renderer->receiveShadows;
            }

            std::string meshError;
            if (existing == renderedSoftBodies.end()) {
                RenderedSoftBody rendered;
                rendered.handle = id.value;
                if (!sink->create(rendered.handle, desc, &meshError)) {
                    lastError = meshError;
                    continue;
                }
                rendered.lastSeen = secondaryFrame;
                renderedSoftBodies.emplace(id, rendered);
            } else {
                if (!sink->update(existing->second.handle, desc, &meshError)) {
                    lastError = meshError;
                    continue;
                }
                existing->second.lastSeen = secondaryFrame;
            }
        }

        for (auto it = renderedSoftBodies.begin(); it != renderedSoftBodies.end();) {
            if (it->second.lastSeen == secondaryFrame) {
                ++it;
                continue;
            }
            sink->destroy(it->second.handle);
            it = renderedSoftBodies.erase(it);
        }
    }
#endif

    bool createRenderDevice(void* nativeWindow, std::string* error) {
        if (device != nullptr) {
            setError(error, "render device is already attached");
            return false;
        }
        if (nativeWindow == nullptr) {
            setError(error, "render device requires a native window handle");
            return false;
        }
        if (!hasRenderer() || renderAssets.scene() == nullptr) {
            setError(error, "renderer is unavailable");
            return false;
        }

        hbn::render::RenderDeviceConfig renderConfig;
        renderConfig.nativeWindow = nativeWindow;
        renderConfig.width = static_cast<std::uint16_t>(config.width);
        renderConfig.height = static_cast<std::uint16_t>(config.height);
#if defined(HBN_PLATFORM_WINDOWS)
        renderConfig.backend = hbn::render::RenderBackend::Direct3D11;
#else
        renderConfig.backend = hbn::render::RenderBackend::Auto;
#endif
        renderConfig.vsync = false;

        auto created = std::make_unique<hbn::render::RenderDevice>();
        std::string renderError;
        if (!created->initialize(renderConfig, *renderAssets.scene(), &renderError)) {
            setError(error, renderError);
            return false;
        }
        ownedDevice = std::move(created);
        device = ownedDevice.get();
#if defined(HBN_HAS_HBG)
        hbn::render::EcsBridgeConfig bridgeConfig;
        bridgeConfig.maxEntitiesPerBatch = 64;
        bridgeConfig.allocatorBytes = 1u << 20;
        bridgeConfig.initialInstanceBytes = 16u << 10;
        bridgeConfig.maxInstanceBytes = 1u << 20;
        bridgeConfig.copyChunkBytes = 4u << 10;
        renderBridge = std::make_unique<hbn::render::EcsBridge>();
        if (!renderBridge->initializeWithResources(ownedDevice->resources(), bridgeConfig,
                                                   &renderError)) {
            renderBridge.reset();
            ownedDevice->shutdown();
            ownedDevice.reset();
            device = nullptr;
            setError(error, renderError);
            return false;
        }
        renderSubmit =
            std::make_unique<hbn::render::RenderSubmitSystem>(*ownedDevice, *renderBridge);
#endif
#if defined(HBN_SESSION_HAS_UI)
        if (uiService != nullptr && !uiService->attachRenderDevice(*ownedDevice, &renderError)) {
            uiService->shutdown();
            uiService.reset();
        }
#endif
        return true;
    }

    bool present(float time, std::string* error) {
        if (device == nullptr || renderAssets.scene() == nullptr) {
            setError(error, "render device is not attached");
            return false;
        }
        std::string renderError;
#if defined(HBN_SESSION_HAS_SECONDARY)
        submitSecondaryMeshes(time);
#endif
        const std::uint16_t width = static_cast<std::uint16_t>(config.width);
        const std::uint16_t height = static_cast<std::uint16_t>(config.height);
        const bool submitted =
            renderSubmit != nullptr
                ? renderSubmit->submit(*world, *renderAssets.scene(), width, height, time,
                                       &renderError)
                : device->render(*renderAssets.scene(), width, height, time, &renderError);
        if (!submitted) {
            setError(error, renderError);
            return false;
        }
        return true;
    }

    bool screenshot(std::string_view path, float time, std::string* error) {
        if (path.empty()) {
            setError(error, "screenshot path is empty");
            return false;
        }
        if (device == nullptr) {
            setError(error, "render device is not attached");
            return false;
        }

        const std::string target(path);
        std::error_code removeError;
        std::filesystem::remove(target, removeError);
        std::string screenshotError;
        if (!device->requestScreenshot(target, &screenshotError)) {
            setError(error, screenshotError);
            return false;
        }
        if (!present(time, error)) {
            return false;
        }
        for (int attempt = 0; attempt < 1000; ++attempt) {
            if (screenshotComplete(target)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        setError(error, "screenshot was not written: " + target);
        return false;
    }
};

RuntimeSystems::RuntimeSystems() : impl_(std::make_unique<Impl>()) {}

RuntimeSystems::~RuntimeSystems() {
    if (impl_) {
        impl_->shutdown();
    }
}

bool RuntimeSystems::attach(hbn::World& world, const RuntimeConfig& config,
                            hbn::asset::AssetService* assets, hbn::render::RenderDevice* device,
                            std::string* error) {
    return attachImpl(world, config, assets, device, nullptr, error);
}

bool RuntimeSystems::attachWithScripts(hbn::World& world, const RuntimeConfig& config,
                                       hbn::asset::AssetService* assets,
                                       hbn::render::RenderDevice* device,
                                       hbn::script::ScriptService& scripts, std::string* error) {
    return attachImpl(world, config, assets, device, &scripts, error);
}

bool RuntimeSystems::attachImpl(hbn::World& world, const RuntimeConfig& config,
                                hbn::asset::AssetService* assets, hbn::render::RenderDevice* device,
                                hbn::script::ScriptService* externalScripts, std::string* error) {
    clearError(error);
    if (!impl_) {
        setError(error, "runtime systems have been moved from");
        return false;
    }
    if (impl_->attached) {
        setError(error, "runtime systems are already attached");
        return false;
    }

    impl_->config = config;
    impl_->world = &world;
    impl_->assets = assets;
    impl_->device = device;
    impl_->externalScripts = externalScripts;
    impl_->lastError.clear();
    impl_->sceneLoaded = false;
    impl_->renderAssets.clear();

    if (assets != nullptr && config.enableRender) {
        const std::uint64_t assetSystem = world.scheduler().add(
            hbn::FramePhase::BeginFrame, "hbn.session.assets", {}, 0,
            [impl = impl_.get()](hbn::World&, float) { impl->updateAssets(); });
        impl_->systemIds.push_back(assetSystem);
        impl_->queueAssets();
    }

    if (config.enablePhysics) {
        impl_->physics = std::make_unique<hbn::physics::PhysicsWorld>();
        hbn::physics::PhysicsConfig physicsConfig;
        physicsConfig.workerThreads = 1;
        std::string physicsError;
        if (!impl_->physics->initialize(physicsConfig, &physicsError)) {
            impl_->shutdown();
            setError(error, physicsError);
            return false;
        }
        const std::uint64_t physicsSystem =
            world.scheduler().add(hbn::FramePhase::FixedUpdate, "hbn.session.physics", {}, 0,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updatePhysics(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(physicsSystem);
    }

#if defined(HBN_SESSION_HAS_SECONDARY)
    if (config.enableSecondary && impl_->physics != nullptr) {
        impl_->softBodySystem = std::make_unique<hbn::secondary::SoftBodySystem>();
        impl_->softBodySystem->setPhysics(impl_->physics.get());
        impl_->softBodySystem->setSourceProvider(
            [impl = impl_.get()](const hbn::asset::AssetGuid& guid,
                                 hbn::secondary::SoftBodySource& source, std::string* sourceError) {
                return impl->loadSoftBodySource(guid, source, sourceError);
            });
        const std::uint64_t softBodySystem =
            hbn::secondary::registerSoftBodySystem(world, *impl_->softBodySystem);
        impl_->systemIds.push_back(softBodySystem);
    }
#endif

#if defined(HBN_SESSION_HAS_PHYSICS2D)
    if (config.enablePhysics2D) {
        impl_->physics2d = std::make_unique<hbn::physics2d::Physics2DWorld>();
        std::string physics2DError;
        if (!impl_->physics2d->initialize(hbn::physics2d::Physics2DConfig{}, &physics2DError)) {
            impl_->shutdown();
            setError(error, physics2DError);
            return false;
        }
        const std::uint64_t physics2DSystem =
            world.scheduler().add(hbn::FramePhase::FixedUpdate, "hbn.session.physics2d", {}, 10,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updatePhysics2D(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(physics2DSystem);
    }
#endif

    if (config.enableAnimation) {
        impl_->animator = std::make_unique<hbn::scene::AnimatorSystem>();
        impl_->animator->setAssetService(assets);
        const std::uint64_t animationSystem =
            world.scheduler().add(hbn::FramePhase::Update, "hbn.session.animation", {}, 10,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updateAnimation(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(animationSystem);
    }

#if defined(HBN_SESSION_HAS_TIMELINE)
    if (config.enableTimeline && hbn::timeline::timelineRuntimeAvailable()) {
        impl_->propertyRegistry = std::make_unique<hbn::AnimatablePropertyRegistry>();
        impl_->propertyRegistry->registerBuiltins();
        impl_->timelineService = std::make_unique<hbn::timeline::TimelineService>();
        impl_->timelineService->setAssetService(assets);
        impl_->timelineService->setPropertyRegistry(impl_->propertyRegistry.get());
        impl_->timelineSystem =
            std::make_unique<hbn::timeline::TimelineSystem>(*impl_->timelineService);
        const std::uint64_t timelineSystem =
            world.scheduler().add(hbn::FramePhase::Update, "hbn.session.timeline", {}, -100,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updateTimeline(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(timelineSystem);
    }
#endif

#if defined(HBN_SESSION_HAS_AUDIO)
    if (config.enableAudio) {
        impl_->audioService = std::make_unique<hbn::audio::AudioService>();
        hbn::audio::AudioDeviceConfig audioConfig;
        audioConfig.openDevice = !config.headless && config.realtime;
        std::string audioError;
        if (impl_->audioService->initialize(audioConfig, &audioError)) {
            impl_->audioSystem = std::make_unique<hbn::audio::AudioSystem>(*impl_->audioService);
            impl_->audioSystem->setAssetService(assets);
            const std::uint64_t audioSystem =
                world.scheduler().add(hbn::FramePhase::Update, "hbn.session.audio", {}, 50,
                                      [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                          impl->updateAudio(target, deltaSeconds);
                                      });
            impl_->systemIds.push_back(audioSystem);
        } else {
            impl_->audioService->shutdown();
            impl_->audioService.reset();
        }
    }
#endif

#if defined(HBN_SESSION_HAS_UI)
    if (config.enableUi) {
        impl_->uiService = std::make_unique<hbn::ui::UiService>();
        hbn::ui::UiConfig uiConfig;
        uiConfig.root = config.projectRoot.empty() ? config.assetsRoot : config.projectRoot;
        uiConfig.width = static_cast<std::uint16_t>(config.width);
        uiConfig.height = static_cast<std::uint16_t>(config.height);
        std::string uiError;
        if (impl_->uiService->initialize(uiConfig, &uiError)) {
            const std::uint64_t uiSystem =
                world.scheduler().add(hbn::FramePhase::LateUpdate, "hbn.session.ui", {}, 0,
                                      [impl = impl_.get()](hbn::World&, float deltaSeconds) {
                                          impl->updateUi(deltaSeconds);
                                      });
            impl_->systemIds.push_back(uiSystem);
        } else {
            impl_->uiService->shutdown();
            impl_->uiService.reset();
        }
    }
#endif

#if defined(HBN_SESSION_HAS_LOCALIZATION)
    if (!impl_->initializeLocalization(error)) {
        impl_->shutdown();
        return false;
    }
#endif

#if defined(HBN_SESSION_HAS_VFX)
    if (config.enableVfx) {
        impl_->vfxSystem = std::make_unique<hbn::vfx::VfxSystem>();
        if (!config.assetsRoot.empty()) {
            impl_->vfxSystem->setAssetRoot(config.assetsRoot);
        }
        const std::uint64_t vfxSystem =
            world.scheduler().add(hbn::FramePhase::PostTransform, "hbn.session.vfx", {}, 100,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updateVfx(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(vfxSystem);
    }
#endif

#if defined(HBN_SESSION_HAS_NAV)
    if (config.enableNav) {
        impl_->navMesh = std::make_unique<hbn::nav::NavMeshService>();
        impl_->navAgents = std::make_unique<hbn::nav::NavAgentSystem>(*impl_->navMesh);
        impl_->navAgents->setTraversalCallback(
            [impl = impl_.get()](const hbn::PersistentId id, const hbn::nav::NavTraversalKind kind,
                                 const hbn::Vec3 from, const hbn::Vec3 to) {
                impl->onNavigationTraversal(hbn::nav::NavTraversalEvent{id, kind, from, to});
            });
        const std::uint64_t navSystem =
            world.scheduler().add(hbn::FramePhase::Update, "hbn.session.nav", {}, 40,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updateNav(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(navSystem);
    }
#endif

#if defined(HBN_SESSION_HAS_AI)
    if (config.enableAi) {
        impl_->behaviorTrees = std::make_unique<hbn::ai::BehaviorTreeService>();
        std::string aiError;
        if (impl_->behaviorTrees->initialize(world, assets, &aiError)) {
            const std::uint64_t aiSystem =
                world.scheduler().add(hbn::FramePhase::FixedUpdate, "hbn.session.ai", {}, -50,
                                      [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                          impl->updateAi(target, deltaSeconds);
                                      });
            impl_->systemIds.push_back(aiSystem);
        } else {
            impl_->behaviorTrees->shutdown();
            impl_->behaviorTrees.reset();
        }
    }
#endif

#if defined(HBN_SESSION_HAS_STREAMING)
    if (config.enableStreaming && !config.worldManifest.empty()) {
        impl_->worldRuntime = std::make_unique<hbn::streaming::WorldRuntime>();
        const std::string root =
            config.projectRoot.empty() ? config.assetsRoot : config.projectRoot;
        std::string streamingError;
        if (impl_->worldRuntime->initialize(resolvePath(root, config.worldManifest), assets,
                                            &streamingError)) {
            const std::uint64_t streamingSystem = world.scheduler().add(
                hbn::FramePhase::Update, "hbn.session.streaming", {}, -50,
                [impl = impl_.get()](hbn::World& target, float) { impl->updateStreaming(target); });
            impl_->systemIds.push_back(streamingSystem);
        } else {
            impl_->worldRuntime.reset();
        }
    }
#endif

#if defined(HBN_SESSION_HAS_TERRAIN)
    impl_->terrainHeight.clear();
    if (impl_->worldRuntime != nullptr) {
        const auto& partition = impl_->worldRuntime->service().partition();
        for (const hbn::streaming::WorldCellDesc& cell : impl_->worldRuntime->manifest().cells) {
            if (cell.terrain.empty()) {
                continue;
            }
            const auto coord = partition.coordForSlot(cell.slot);
            if (!coord.has_value()) {
                continue;
            }
            std::string terrainError;
            if (!hbn::terrain::loadTerrainHeightChunk(
                    assets, impl_->worldRuntime->packaged(), impl_->worldRuntime->root(),
                    cell.terrain, partition.cellMin(*coord), impl_->terrainHeight, &terrainError)) {
                (void)terrainError;
            }
        }
    }
#endif

#if defined(HBN_SESSION_HAS_VEGETATION)
    if (config.enableVegetation && impl_->worldRuntime != nullptr && assets != nullptr) {
        impl_->vegetation = std::make_unique<hbn::vegetation::VegetationRuntime>();
        hbn::vegetation::VegetationRuntimeConfig vegetationConfig;
        vegetationConfig.densityWidth = 1024;
        vegetationConfig.densityHeight = 1024;
        vegetationConfig.render.maxVisibleInstances = 100'000;
#if defined(HBN_HAS_HBG)
        vegetationConfig.render.instancing = true;
        vegetationConfig.render.lodFadeSeconds = 0.25f;
        vegetationConfig.render.wind = true;
#endif
        std::string vegetationError;
#if defined(HBN_SESSION_HAS_TERRAIN)
        hbn::vegetation::VegetationHeightSampler heightSampler = [impl = impl_.get()](float x,
                                                                                      float z) {
            return impl->terrainHeight.sampleHeightWorld(hbn::Vec3{x, 0.0f, z});
        };
#else
        hbn::vegetation::VegetationHeightSampler heightSampler;
#endif
        if (impl_->vegetation->initialize(world, *assets, impl_->renderAssets,
                                          impl_->worldRuntime->service(), std::move(heightSampler),
                                          vegetationConfig, &vegetationError)) {
            const std::uint64_t vegetationSystem = world.scheduler().add(
                hbn::FramePhase::PostTransform, "hbn.session.vegetation", {}, 20,
                [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                    impl->updateVegetation(target, deltaSeconds);
                });
            impl_->systemIds.push_back(vegetationSystem);
        } else {
            impl_->vegetation.reset();
            impl_->lastError = vegetationError;
        }
    }
#endif

#if defined(HBN_SESSION_HAS_WATER)
    if (config.enableWater && impl_->worldRuntime != nullptr && hasRenderer()) {
        impl_->water = std::make_unique<hbn::water::WaterRuntime>();
        hbn::water::WaterRuntimeConfig waterConfig;
        waterConfig.root = impl_->worldRuntime->root();
        waterConfig.packaged = impl_->worldRuntime->packaged();
        waterConfig.settingsAddress = impl_->worldRuntime->manifest().settings.water;
        waterConfig.system.surface.resolution = 16;
        waterConfig.system.surface.textureResolution = 64;
#if defined(HBN_SESSION_HAS_TERRAIN)
        hbn::water::WaterHeightSampler waterHeight = [impl = impl_.get()](hbn::Vec3 position) {
            return impl->terrainHeight.sampleHeightWorld(position);
        };
#else
        hbn::water::WaterHeightSampler waterHeight;
#endif
        std::string waterError;
        if (!impl_->water->initialize(world, assets, impl_->renderAssets,
                                      impl_->worldRuntime->service(), std::move(waterHeight),
                                      std::move(waterConfig), &waterError)) {
            impl_->water.reset();
            impl_->lastError = waterError;
        } else {
            const std::uint64_t waterSystem = world.scheduler().add(
                hbn::FramePhase::PostTransform, "hbn.session.water", {}, 21,
                [impl = impl_.get()](hbn::World& target, float) { impl->updateWater(target); });
            impl_->systemIds.push_back(waterSystem);
        }
    }
#endif
    const std::uint64_t transformSystem = world.scheduler().add(
        hbn::FramePhase::PreTransform, "hbn.session.transforms", {}, 0,
        [impl = impl_.get()](hbn::World& target, float) { impl->updateTransforms(target); });
    impl_->systemIds.push_back(transformSystem);

    if (hasRenderer() && config.enableRender) {
        impl_->resolver = std::make_unique<hbn::scene::SceneResolveSystem>();
        impl_->spriteResolver = std::make_unique<hbn::scene::SpriteResolveSystem>();
        impl_->planarLightResolver = std::make_unique<hbn::scene::PlanarLightResolveSystem>();
        impl_->camera = std::make_unique<hbn::scene::CameraPipeline>();
        impl_->lightSync = std::make_unique<hbn::scene::LightSyncSystem>();
        const std::uint64_t sceneSystem =
            world.scheduler().add(hbn::FramePhase::PostTransform, "hbn.session.scene", {}, 0,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updateScene(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(sceneSystem);
    }

    if (config.enableScripts && externalScripts != nullptr) {
        impl_->scriptSystem = std::make_unique<hbn::script::ScriptUpdateSystem>(*externalScripts);
        impl_->scriptHandles = hbn::script::attachScriptSystems(world, *impl_->scriptSystem);
    } else if (config.enableScripts && !config.scriptAssembly.empty()) {
        impl_->scripts = std::make_unique<hbn::script::ScriptService>();
        const std::string scriptRoot =
            config.projectRoot.empty() ? config.assetsRoot : config.projectRoot;
        hbn::script::ScriptServiceConfig scriptConfig;
        scriptConfig.runtimeConfigPath =
            resolvePath(scriptRoot, config.scriptRuntimeConfig).string();
        scriptConfig.bootstrapAssemblyPath =
            resolvePath(scriptRoot, config.scriptBootstrap).string();

        std::vector<std::byte> assembly;
        std::string scriptError;
        if (!readFile(resolvePath(scriptRoot, config.scriptAssembly), assembly, &scriptError) ||
            assembly.empty()) {
            impl_->shutdown();
            setError(error, scriptError.empty() ? "script assembly is empty" : scriptError);
            return false;
        }
        if (!impl_->scripts->initialize(scriptConfig, &scriptError)) {
            impl_->scripts->shutdown();
            impl_->scripts.reset();
            impl_->shutdown();
            setError(error, scriptError);
            return false;
        }
        if (!impl_->scripts->loadProject(assembly, &scriptError)) {
            impl_->scripts->shutdown();
            impl_->scripts.reset();
            impl_->shutdown();
            setError(error, scriptError);
            return false;
        }
        hbn::session::ScriptRuntimeServices scriptServices;
        scriptServices.world = &world;
        scriptServices.assets = impl_->assets;
        scriptServices.animators = impl_->animator.get();
#if defined(HBN_SESSION_HAS_AUDIO)
        scriptServices.audio = impl_->audioService.get();
#endif
#if defined(HBN_SESSION_HAS_NAV)
        scriptServices.navMesh = impl_->navMesh.get();
        scriptServices.navAgents = impl_->navAgents.get();
#endif
#if defined(HBN_SESSION_HAS_AI)
        scriptServices.behaviorTrees = impl_->behaviorTrees.get();
#endif
#if defined(HBN_SESSION_HAS_UI)
        scriptServices.ui = impl_->uiService.get();
#endif
#if defined(HBN_SESSION_HAS_LOCALIZATION)
        scriptServices.localization = impl_->localizationText.get();
        scriptServices.localizationRuntime = impl_->localizationRuntime.get();
#endif
        scriptServices.sceneSave = [this](const std::string_view path) {
            if (impl_ == nullptr || impl_->world == nullptr) {
                return false;
            }
            return saveScene(*impl_->world, path);
        };
        scriptServices.loadScene = [this](const std::string_view path, std::string* sceneError) {
            if (impl_ == nullptr || impl_->world == nullptr) {
                if (sceneError != nullptr) {
                    *sceneError = "runtime systems are not attached";
                }
                return false;
            }
            return loadScene(*impl_->world, path, sceneError);
        };
        hbn::session::makeScriptRuntimeBindings(scriptServices).apply(*impl_->scripts);
        impl_->scriptSystem = std::make_unique<hbn::script::ScriptUpdateSystem>(*impl_->scripts);
        impl_->scriptHandles = hbn::script::attachScriptSystems(world, *impl_->scriptSystem);
    }

    impl_->attached = true;
    return true;
}

void RuntimeSystems::detach(hbn::World&) {
    if (!impl_ || !impl_->attached) {
        return;
    }
    impl_->shutdown();
}

hbn::physics::PhysicsWorld* RuntimeSystems::physics() noexcept {
    return impl_ ? impl_->physics.get() : nullptr;
}

const hbn::physics::PhysicsWorld* RuntimeSystems::physics() const noexcept {
    return impl_ ? impl_->physics.get() : nullptr;
}

hbn::physics2d::Physics2DWorld* RuntimeSystems::physics2D() noexcept {
#if defined(HBN_SESSION_HAS_PHYSICS2D)
    return impl_ ? impl_->physics2d.get() : nullptr;
#else
    return nullptr;
#endif
}

const hbn::physics2d::Physics2DWorld* RuntimeSystems::physics2D() const noexcept {
#if defined(HBN_SESSION_HAS_PHYSICS2D)
    return impl_ ? impl_->physics2d.get() : nullptr;
#else
    return nullptr;
#endif
}

hbn::script::ScriptService* RuntimeSystems::scriptService() noexcept {
    if (!impl_) {
        return nullptr;
    }
    return impl_->scripts != nullptr ? impl_->scripts.get() : impl_->externalScripts;
}

const hbn::script::ScriptService* RuntimeSystems::scriptService() const noexcept {
    if (!impl_) {
        return nullptr;
    }
    return impl_->scripts != nullptr ? impl_->scripts.get() : impl_->externalScripts;
}

hbn::ui::UiService* RuntimeSystems::uiService() noexcept {
#if defined(HBN_SESSION_HAS_UI)
    return impl_ ? impl_->uiService.get() : nullptr;
#else
    return nullptr;
#endif
}

const hbn::ui::UiService* RuntimeSystems::uiService() const noexcept {
#if defined(HBN_SESSION_HAS_UI)
    return impl_ ? impl_->uiService.get() : nullptr;
#else
    return nullptr;
#endif
}

hbn::asset::AssetService* RuntimeSystems::assetService() noexcept {
    return impl_ ? impl_->assets : nullptr;
}

const hbn::asset::AssetService* RuntimeSystems::assetService() const noexcept {
    return impl_ ? impl_->assets : nullptr;
}

hbn::audio::AudioService* RuntimeSystems::audioService() noexcept {
#if defined(HBN_SESSION_HAS_AUDIO)
    return impl_ ? impl_->audioService.get() : nullptr;
#else
    return nullptr;
#endif
}

const hbn::audio::AudioService* RuntimeSystems::audioService() const noexcept {
#if defined(HBN_SESSION_HAS_AUDIO)
    return impl_ ? impl_->audioService.get() : nullptr;
#else
    return nullptr;
#endif
}

hbn::scene::AnimatorSystem* RuntimeSystems::animatorSystem() noexcept {
    return impl_ ? impl_->animator.get() : nullptr;
}

const hbn::scene::AnimatorSystem* RuntimeSystems::animatorSystem() const noexcept {
    return impl_ ? impl_->animator.get() : nullptr;
}

hbn::script::ScriptUpdateSystem* RuntimeSystems::scriptSystem() noexcept {
    return impl_ ? impl_->scriptSystem.get() : nullptr;
}

const hbn::script::ScriptUpdateSystem* RuntimeSystems::scriptSystem() const noexcept {
    return impl_ ? impl_->scriptSystem.get() : nullptr;
}

bool RuntimeSystems::setLocale(const std::string_view tag, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
#if defined(HBN_SESSION_HAS_LOCALIZATION)
    return impl_->setLocale(tag, error);
#else
    (void)tag;
    setError(error, "localization is not enabled");
    return false;
#endif
}

std::string RuntimeSystems::locale() const {
#if defined(HBN_SESSION_HAS_LOCALIZATION)
    return impl_ && impl_->localizationText != nullptr
               ? std::string(impl_->localizationText->locale())
               : std::string{};
#else
    return {};
#endif
}

std::string RuntimeSystems::localize(const std::string_view key) const {
#if defined(HBN_SESSION_HAS_LOCALIZATION)
    return impl_ && impl_->localizationText != nullptr ? impl_->localizationText->translate(key)
                                                       : std::string{};
#else
    (void)key;
    return {};
#endif
}

std::string RuntimeSystems::lastError() const {
    if (!impl_) {
        return {};
    }
    if (impl_->scriptSystem != nullptr && !impl_->scriptSystem->lastError().empty()) {
        return impl_->scriptSystem->lastError();
    }
    if (impl_->scripts != nullptr && !impl_->scripts->lastError().empty()) {
        return impl_->scripts->lastError();
    }
    return impl_->lastError;
}

bool RuntimeSystems::loadScene(hbn::World& world, std::string_view path, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
    if (impl_->world != &world) {
        setError(error, "runtime systems are attached to a different world");
        return false;
    }
    if (impl_->sceneLoaded) {
        setError(error, "runtime systems already loaded a scene");
        return false;
    }
    return loadSceneInternal(world, path, false, error);
}

bool RuntimeSystems::replaceScene(hbn::World& world, std::string_view path, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
    if (impl_->world != &world) {
        setError(error, "runtime systems are attached to a different world");
        return false;
    }
    return loadSceneInternal(world, path, true, error);
}

bool RuntimeSystems::unloadScene(hbn::World& world, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
    if (impl_->world != &world) {
        setError(error, "runtime systems are attached to a different world");
        return false;
    }
    for (const entt::entity entity : world.registry().view<entt::entity>()) {
        world.commands().destroy(entity);
    }
    world.endFrame(0.0F);
    impl_->sceneLoaded = false;
    return true;
}

bool RuntimeSystems::saveScene(hbn::World& world, std::string_view path, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
    if (impl_->world != &world) {
        setError(error, "runtime systems are attached to a different world");
        return false;
    }
    std::string scenePath(path);
    if (scenePath.empty()) {
        scenePath = impl_->currentScene;
    }
    if (scenePath.empty()) {
        setError(error, "scene path is empty");
        return false;
    }
    const std::string sceneRoot =
        impl_->config.projectRoot.empty() ? impl_->config.assetsRoot : impl_->config.projectRoot;
    const std::filesystem::path resolved = resolvePath(sceneRoot, scenePath);
    std::unique_ptr<hbn::platform::IFileSystem> files = hbn::platform::createFileSystem();
    if (files == nullptr) {
        setError(error, "file system is unavailable");
        return false;
    }
    std::string message;
    if (!hbn::scene::SceneWriter::save(world, {}, resolved.string(), *files, &message)) {
        setError(error, message.empty() ? "scene save failed" : message);
        return false;
    }
    impl_->currentScene = scenePath;
    return true;
}

bool RuntimeSystems::loadSceneInternal(hbn::World& world, std::string_view path, bool replace,
                                       std::string* error) {
    std::string scenePath(path);
    if (scenePath.empty()) {
        scenePath = impl_->config.scene;
    }
    if (scenePath.empty()) {
        setError(error, "scene path is empty");
        return false;
    }

    const std::string sceneRoot =
        impl_->config.projectRoot.empty() ? impl_->config.assetsRoot : impl_->config.projectRoot;
    const std::filesystem::path resolved = resolvePath(sceneRoot, scenePath);
    std::vector<std::byte> bytes;
    std::string fileError;
    if (!readFile(resolved, bytes, &fileError)) {
        setError(error, fileError);
        return false;
    }

    hbn::scene::SceneData scene;
    std::string sceneError;
    if (!hbn::scene::SceneLoader::decode(bytes, scene, &sceneError)) {
        setError(error, sceneError);
        return false;
    }

    if (replace) {
        hbn::World staging;
        hbn::scene::SceneLoader stagingLoader;
        if (!stagingLoader.instantiate(scene, staging, &sceneError)) {
            setError(error, sceneError);
            return false;
        }
        for (const entt::entity entity : world.registry().view<entt::entity>()) {
            world.commands().destroy(entity);
        }
        world.endFrame(0.0F);
    }

    hbn::scene::SceneLoader loader;
    if (!loader.instantiate(scene, world, &sceneError)) {
        setError(error, sceneError);
        return false;
    }
    if (world.registry().view<hbn::Camera>().empty()) {
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::Camera camera;
            camera.aspect = 16.0F / 9.0F;
            camera.clearColor = hbn::Vec4{0.02F, 0.02F, 0.08F, 1.0F};
            world.registry().emplace<hbn::Camera>(entity, camera);
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{0.0F, 0.0F, 3.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    }
    world.endFrame(0.0F);
    impl_->startTimelinePlayers(world);
    impl_->sceneLoaded = true;
    impl_->currentScene = scenePath;
    return true;
}

RuntimeStats RuntimeSystems::stats(const hbn::World& world) const {
    RuntimeStats result;
    if (!impl_) {
        return result;
    }

    result.entities = world.registry().view<const hbn::PersistentId>().size();
    if (impl_->physics != nullptr) {
        result.physicsBodies = impl_->physics->stats().bodies;
    }
#if defined(HBN_SESSION_HAS_SECONDARY)
    if (impl_->softBodySystem != nullptr) {
        const hbn::secondary::SoftBodyStats& softBody = impl_->softBodySystem->stats();
        result.features.secondary = true;
        result.softBodyInstances = softBody.instances;
        result.softBodyActive = softBody.active;
    }
    if (impl_->device != nullptr) {
        if (const hbn::render::DynamicMeshSink* sink = impl_->device->dynamicMeshSink();
            sink != nullptr) {
            const hbn::render::DynamicMeshStats dynamic = sink->stats();
            result.secondaryMeshes = dynamic.liveMeshes;
            result.secondaryDrawCalls = dynamic.drawCalls;
        }
    }
#endif
#if defined(HBN_SESSION_HAS_PHYSICS2D)
    if (impl_->physics2d != nullptr) {
        result.physics2DBodies = impl_->physics2d->stats().bodies;
    }
#endif
    if (impl_->scriptSystem != nullptr) {
        result.scriptsActive = impl_->scriptSystem->activeCount();
        if (!impl_->scriptSystem->lastError().empty()) {
            result.lastError = impl_->scriptSystem->lastError();
        }
    }
    if (impl_->scripts != nullptr) {
        result.scriptsFailed = impl_->scripts->stats().exceptionCount;
    } else if (impl_->externalScripts != nullptr) {
        result.scriptsFailed = impl_->externalScripts->stats().exceptionCount;
    }
    const hbn::script::ScriptService* scriptService =
        impl_->scripts != nullptr ? impl_->scripts.get() : impl_->externalScripts;
    if (result.lastError.empty() && scriptService != nullptr) {
        result.lastError = scriptService->lastError();
    }
    if (impl_->resolver != nullptr) {
        result.renderObjects = impl_->resolver->stats().resolved;
    }
    if (impl_->spriteResolver != nullptr) {
        result.spritesResolved = impl_->spriteResolver->stats().resolved;
    }
    if (impl_->planarLightResolver != nullptr) {
        const hbn::scene::PlanarLightStats& planar = impl_->planarLightResolver->stats();
        result.planarLights = planar.resolvedLights;
        result.planarShadowCasters = planar.resolvedShadowCasters;
    }
#if defined(HBN_SESSION_HAS_AUDIO)
    if (impl_->audioService != nullptr) {
        const hbn::audio::AudioStats audio = impl_->audioService->stats();
        result.features.audio = true;
        result.audioVoices = audio.voices;
        result.audioPlaying = audio.playing;
    }
#endif
#if defined(HBN_SESSION_HAS_TIMELINE)
    if (impl_->timelineService != nullptr) {
        result.features.timeline = true;
        result.timelinePlayers = impl_->timelineService->stats().players;
        result.timelinePlaying = impl_->timelineService->stats().playing;
    }
#endif
#if defined(HBN_SESSION_HAS_UI)
    result.features.ui = impl_->uiService != nullptr;
#endif
#if defined(HBN_SESSION_HAS_LOCALIZATION)
    result.features.localization = impl_->localizationText != nullptr;
    if (impl_->localizationText != nullptr) {
        result.locale = std::string(impl_->localizationText->locale());
    }
#endif
#if defined(HBN_SESSION_HAS_VFX)
    if (impl_->vfxSystem != nullptr) {
        result.features.vfx = true;
        result.vfxParticles = impl_->vfxSystem->activeParticles();
    }
#endif
#if defined(HBN_SESSION_HAS_NAV)
    if (impl_->navMesh != nullptr) {
        result.features.nav = true;
        result.navAgents = world.registry().view<const hbn::NavAgent>().size();
    }
#endif
#if defined(HBN_SESSION_HAS_AI)
    if (impl_->behaviorTrees != nullptr) {
        result.features.ai = true;
        result.behaviorTrees = impl_->behaviorTrees->stats().instances;
    }
#endif
#if defined(HBN_SESSION_HAS_STREAMING)
    if (impl_->worldRuntime != nullptr) {
        result.features.streaming = true;
        result.streamingCells = impl_->worldRuntime->service().stats().activeCells;
    }
#endif
#if defined(HBN_SESSION_HAS_VEGETATION)
    if (impl_->vegetation != nullptr) {
        result.features.vegetation = true;
    }
#endif
#if defined(HBN_SESSION_HAS_WATER)
    if (impl_->water != nullptr) {
        result.features.water = true;
    }
#endif
    if (result.lastError.empty()) {
        result.lastError = impl_->lastError;
    }
    return result;
}

bool RuntimeSystems::createRenderDevice(void* nativeWindow, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
    return impl_->createRenderDevice(nativeWindow, error);
}

bool RuntimeSystems::present(float time, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
    return impl_->present(time, error);
}

bool RuntimeSystems::screenshot(std::string_view path, float time, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
    return impl_->screenshot(path, time, error);
}

struct RuntimeSession::Impl {
    hbn::InputService* inputService() {
        if (!config.enableInput) {
            return nullptr;
        }
        if (loop != nullptr) {
            return &loop->input();
        }
        return input.initialized() ? &input : nullptr;
    }

    const hbn::InputService* inputService() const {
        if (!config.enableInput) {
            return nullptr;
        }
        if (loop != nullptr) {
            return &loop->input();
        }
        return input.initialized() ? &input : nullptr;
    }

    void updateScriptInput() {
        hbn::script::ScriptService* scripts = systems.scriptService();
        if (scripts == nullptr) {
            return;
        }
        const hbn::InputService* service = inputService();
        scripts->setInputState(service != nullptr ? toScriptInputState(service->snapshot())
                                                  : hbn::script::ScriptInputState{});
    }

    bool queueSceneRequest(const hbn::script::ScriptSceneOperation operation,
                           const std::string_view path, std::string* error) {
        if (hasPendingSceneRequest || sceneLoading) {
            setError(error, "scene request already pending");
            return false;
        }
        hasPendingSceneRequest = true;
        pendingSceneOperation = operation;
        pendingScenePath = std::string(path);
        sceneLoading = true;
        sceneError.clear();
        return true;
    }

    hbn::script::ScriptSceneStatus sceneStatus() const {
        hbn::script::ScriptSceneStatus status;
        status.loaded = sceneLoaded;
        status.loading = sceneLoading;
        status.currentPath = currentScenePath;
        status.lastError = sceneError;
        return status;
    }

    void processSceneRequest() {
        if (!hasPendingSceneRequest) {
            return;
        }
        const hbn::script::ScriptSceneOperation operation = pendingSceneOperation;
        std::string path = std::move(pendingScenePath);
        pendingScenePath.clear();
        pendingSceneOperation = hbn::script::ScriptSceneOperation::Load;
        hasPendingSceneRequest = false;
        sceneLoading = false;

        std::string error;
        bool succeeded = false;
        switch (operation) {
        case hbn::script::ScriptSceneOperation::Load:
            succeeded = systems.replaceScene(world, path, &error);
            if (succeeded) {
                currentScenePath = path;
                sceneLoaded = true;
            }
            break;
        case hbn::script::ScriptSceneOperation::Reload:
            if (currentScenePath.empty()) {
                error = "no scene to reload";
                break;
            }
            succeeded = systems.replaceScene(world, currentScenePath, &error);
            break;
        case hbn::script::ScriptSceneOperation::Unload:
            succeeded = systems.unloadScene(world, &error);
            if (succeeded) {
                currentScenePath.clear();
                sceneLoaded = false;
            }
            break;
        }
        sceneError = succeeded ? std::string{} : error;
    }

    hbn::World world;
    RuntimeSystems systems;
    RuntimeConfig config;
    RuntimeStats stats;
    hbn::InputService input;
    std::unique_ptr<hbn::asset::AssetService> assets;
    std::unique_ptr<hbn::app::FrameLoop> loop;
    std::string renderError;
    std::string currentScenePath;
    std::string sceneError;
    std::string pendingScenePath;
    hbn::script::ScriptSceneOperation pendingSceneOperation =
        hbn::script::ScriptSceneOperation::Load;
    bool hasPendingSceneRequest = false;
    bool sceneLoaded = false;
    bool sceneLoading = false;
    double time = 0.0;
    bool initialized = false;
};

RuntimeSession::RuntimeSession() : impl_(std::make_unique<Impl>()) {}

RuntimeSession::~RuntimeSession() { shutdown(); }

bool RuntimeSession::initialize(const RuntimeConfig& config, std::string* error) {
    clearError(error);
    if (!impl_) {
        setError(error, "runtime session has been moved from");
        return false;
    }
    if (impl_->initialized) {
        setError(error, "runtime session is already initialized");
        return false;
    }

    impl_->config = config;
    impl_->stats = {};
    impl_->renderError.clear();
    impl_->time = 0.0;

    if (!config.assetsRoot.empty()) {
        hbn::asset::AssetConfig assetConfig;
        assetConfig.root = config.assetsRoot;
        assetConfig.packageName = config.package;
        assetConfig.workerThreads = 1;
        assetConfig.frameBudgetMs = 2.0;
        impl_->assets = std::make_unique<hbn::asset::AssetService>();
        std::string assetError;
        if (!impl_->assets->initialize(assetConfig, &assetError)) {
            impl_->assets->shutdown();
            impl_->assets.reset();
            setError(error, assetError);
            return false;
        }
    }

    if (config.headless && config.enableInput) {
        hbn::InputConfig inputConfig = makeInputConfig(config, impl_->assets.get());
        inputConfig.enableInHeadless = true;
        std::string inputError;
        if (!impl_->input.initialize(inputConfig, nullptr, &inputError)) {
            HBN_LOG_WARN("session") << "input unavailable: " << inputError;
        }
    }

    if (!config.headless) {
        impl_->loop = std::make_unique<hbn::app::FrameLoop>(impl_->world);
        hbn::app::FrameLoopConfig loopConfig;
        loopConfig.headless = false;
        loopConfig.realtime = config.realtime;
        loopConfig.requireInput = false;
        loopConfig.enableInput = config.enableInput;
        loopConfig.maxFrames = 0;
        loopConfig.fixedDeltaTime = config.fixedDelta;
        loopConfig.window.width = config.width;
        loopConfig.window.height = config.height;
        loopConfig.window.title = "hobi_new";
        loopConfig.input = makeInputConfig(config, impl_->assets.get());
        std::string loopError;
        if (!impl_->loop->initialize(loopConfig, &loopError)) {
            impl_->loop.reset();
            if (impl_->assets != nullptr) {
                impl_->assets->shutdown();
                impl_->assets.reset();
            }
            setError(error, loopError);
            return false;
        }
    }

    std::string attachError;
    if (!impl_->systems.attach(impl_->world, config, impl_->assets.get(), nullptr, &attachError)) {
        if (impl_->loop != nullptr) {
            impl_->loop->shutdown();
            impl_->loop.reset();
        }
        impl_->input.shutdown();
        if (impl_->assets != nullptr) {
            impl_->assets->shutdown();
            impl_->assets.reset();
        }
        setError(error, attachError);
        return false;
    }

    if (hbn::script::ScriptService* scripts = impl_->systems.scriptService()) {
        hbn::session::ScriptRuntimeBindings runtimeBindings;
        runtimeBindings.sceneRequest =
            [impl = impl_.get()](const hbn::script::ScriptSceneOperation operation,
                                 const std::string_view path, std::string* sceneError) {
                return impl->queueSceneRequest(operation, path, sceneError);
            };
        runtimeBindings.sceneStatus = [impl = impl_.get()]() { return impl->sceneStatus(); };
        if (hbn::InputService* input = impl_->inputService()) {
            runtimeBindings.inputQuery =
                hbn::session::makeScriptInputQueryCallback(*input, impl_->systems.uiService());
        }
        runtimeBindings.applyInputAndScene(*scripts);
    }

    if (impl_->loop != nullptr) {
        std::string renderError;
        if (!impl_->systems.createRenderDevice(impl_->loop->nativeWindowHandle(), &renderError)) {
            impl_->systems.detach(impl_->world);
            impl_->loop->shutdown();
            impl_->loop.reset();
            if (impl_->assets != nullptr) {
                impl_->assets->shutdown();
                impl_->assets.reset();
            }
            setError(error, renderError);
            return false;
        }
        impl_->loop->setPresentCallback([impl = impl_.get()]() {
            std::string error;
            if (!impl->systems.present(static_cast<float>(impl->loop->time().time()), &error)) {
                impl->renderError = std::move(error);
            }
        });
    }
    if (impl_->loop != nullptr) {
        impl_->loop->setPreFrameCallback([impl = impl_.get()]() { impl->updateScriptInput(); });
    }

    impl_->initialized = true;
    return true;
}

bool RuntimeSession::loadScene(std::string_view path, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->initialized) {
        setError(error, "runtime session is not initialized");
        return false;
    }
    const bool loaded = impl_->systems.loadScene(impl_->world, path, error);
    if (loaded) {
        impl_->currentScenePath = std::string(path);
        impl_->sceneLoaded = true;
        impl_->sceneLoading = false;
        impl_->sceneError.clear();
    } else if (error != nullptr) {
        impl_->sceneError = *error;
    }
    return loaded;
}

bool RuntimeSession::step(float dt, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->initialized) {
        setError(error, "runtime session is not initialized");
        return false;
    }

    const auto start = std::chrono::steady_clock::now();
    if (impl_->loop != nullptr) {
        impl_->renderError.clear();
        if (!impl_->loop->step(dt)) {
            setError(error, "frame loop stopped");
            return false;
        }
        if (!impl_->renderError.empty()) {
            setError(error, impl_->renderError);
            return false;
        }
    } else {
        if (impl_->input.initialized()) {
            impl_->input.update(dt);
        }
        impl_->updateScriptInput();
        impl_->world.runFrame(dt);
    }
    impl_->processSceneRequest();

    impl_->time += dt;
    ++impl_->stats.frame;
    impl_->stats.frameMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return true;
}

bool RuntimeSession::runFrames(std::uint64_t count, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->initialized) {
        setError(error, "runtime session is not initialized");
        return false;
    }

    const float dt = static_cast<float>(impl_->config.fixedDelta);
    for (std::uint64_t frame = 0; frame < count; ++frame) {
        if (!step(dt, error)) {
            return false;
        }
    }
    return true;
}

bool RuntimeSession::screenshot(std::string_view path, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->initialized) {
        setError(error, "runtime session is not initialized");
        return false;
    }
    return impl_->systems.screenshot(path, static_cast<float>(impl_->time), error);
}

hbn::World& RuntimeSession::world() { return impl_->world; }

const hbn::World& RuntimeSession::world() const { return impl_->world; }

hbn::InputService* RuntimeSession::input() { return impl_->inputService(); }

const hbn::InputService* RuntimeSession::input() const { return impl_->inputService(); }

bool RuntimeSession::setLocale(const std::string_view tag, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->initialized) {
        setError(error, "runtime session is not initialized");
        return false;
    }
    return impl_->systems.setLocale(tag, error);
}

std::string RuntimeSession::locale() const {
    return impl_ ? impl_->systems.locale() : std::string{};
}

std::string RuntimeSession::localize(const std::string_view key) const {
    return impl_ ? impl_->systems.localize(key) : std::string{};
}

RuntimeStats RuntimeSession::stats() const {
    if (!impl_) {
        return {};
    }
    RuntimeStats result = impl_->systems.stats(impl_->world);
    result.frame = impl_->stats.frame;
    result.frameMs = impl_->stats.frameMs;
    const hbn::InputService* input = impl_->inputService();
    result.inputAvailable = input != nullptr && input->initialized();
    result.inputActions = result.inputAvailable ? input->actions().size() : 0;
    result.inputRebindActive = false;
    if (!impl_->renderError.empty()) {
        result.lastError = impl_->renderError;
    }
    if (result.lastError.empty() && !impl_->sceneError.empty()) {
        result.lastError = impl_->sceneError;
    }
    return result;
}

void RuntimeSession::shutdown() {
    if (!impl_) {
        return;
    }
    if (impl_->loop != nullptr) {
        impl_->loop->setPresentCallback({});
    }
    if (impl_->initialized) {
        impl_->systems.detach(impl_->world);
    }
    if (impl_->loop != nullptr) {
        impl_->loop->shutdown();
        impl_->loop.reset();
    }
    impl_->input.shutdown();
    if (impl_->assets != nullptr) {
        impl_->assets->shutdown();
        impl_->assets.reset();
    }
    impl_->stats = {};
    impl_->config = {};
    impl_->renderError.clear();
    impl_->time = 0.0;
    impl_->initialized = false;
}

} // namespace hbn::session
