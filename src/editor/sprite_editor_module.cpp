#include <hbn/editor/sprite_editor_module.hpp>

#include <algorithm>
#include <utility>

namespace hbn::editor {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

bool SpriteEditorModuleRegistry::registerModule(std::unique_ptr<SpriteEditorModule> module,
                                                std::string* error) {
    if (module == nullptr) {
        return fail(error, "sprite editor module is null");
    }
    if (module->id().empty()) {
        return fail(error, "sprite editor module id must not be empty");
    }
    if (module->moduleName().empty()) {
        return fail(error, "sprite editor module name must not be empty");
    }
    if (find(module->id()) != nullptr) {
        return fail(error, "sprite editor module id already registered");
    }
    modules_.push_back(std::move(module));
    return true;
}

bool SpriteEditorModuleRegistry::unregisterModule(std::string_view id) {
    const auto found = std::find_if(modules_.begin(), modules_.end(),
                                    [id](const auto& module) { return module->id() == id; });
    if (found == modules_.end()) {
        return false;
    }
    if (activeId_ == id) {
        (*found)->deactivate();
        activeId_.clear();
    }
    modules_.erase(found);
    return true;
}

void SpriteEditorModuleRegistry::clear() {
    deactivate();
    modules_.clear();
}

const SpriteEditorModule* SpriteEditorModuleRegistry::find(std::string_view id) const noexcept {
    const auto found = std::find_if(modules_.begin(), modules_.end(),
                                    [id](const auto& module) { return module->id() == id; });
    return found == modules_.end() ? nullptr : found->get();
}

SpriteEditorModule* SpriteEditorModuleRegistry::findMutable(const std::string_view id) noexcept {
    const auto found = std::find_if(modules_.begin(), modules_.end(),
                                    [id](const auto& module) { return module->id() == id; });
    return found == modules_.end() ? nullptr : found->get();
}

std::vector<const SpriteEditorModule*> SpriteEditorModuleRegistry::modules() const {
    std::vector<const SpriteEditorModule*> result;
    result.reserve(modules_.size());
    for (const auto& module : modules_) {
        result.push_back(module.get());
    }
    return result;
}

std::size_t SpriteEditorModuleRegistry::size() const noexcept { return modules_.size(); }

const std::string& SpriteEditorModuleRegistry::activeId() const noexcept { return activeId_; }

bool SpriteEditorModuleRegistry::canActivate(std::string_view id,
                                             const SpriteEditorDataProvider& provider) const {
    const SpriteEditorModule* module = find(id);
    if (module == nullptr || !module->canBeActivated(provider)) {
        return false;
    }
    for (const std::string_view required : module->requiredDataProviders()) {
        if (!provider.hasDataProvider(required)) {
            return false;
        }
    }
    return true;
}

bool SpriteEditorModuleRegistry::activate(std::string_view id, SpriteEditorDataProvider& provider,
                                          std::string* error) {
    SpriteEditorModule* module = findMutable(id);
    if (module == nullptr) {
        return fail(error, "sprite editor module was not found");
    }
    for (const std::string_view required : module->requiredDataProviders()) {
        if (!provider.hasDataProvider(required)) {
            return fail(error, "sprite editor module requires data provider '" +
                                   std::string(required) + "'");
        }
    }
    if (!module->canBeActivated(provider)) {
        return fail(error, "sprite editor module cannot be activated");
    }
    if (!activeId_.empty()) {
        deactivate();
    }
    if (!module->activate(provider, error)) {
        return false;
    }
    activeId_ = std::string(id);
    return true;
}

void SpriteEditorModuleRegistry::deactivate() {
    if (activeId_.empty()) {
        return;
    }
    if (SpriteEditorModule* module = findMutable(activeId_); module != nullptr) {
        module->deactivate();
    }
    activeId_.clear();
}

bool SpriteEditorModuleRegistry::applyActive(SpriteEditorDataProvider& provider,
                                             std::string* error) {
    if (activeId_.empty()) {
        return true;
    }
    SpriteEditorModule* module = findMutable(activeId_);
    if (module == nullptr) {
        return fail(error, "active sprite editor module was not found");
    }
    return module->apply(provider, error);
}

bool SpriteEditorModuleRegistry::revertActive(SpriteEditorDataProvider& provider,
                                              std::string* error) {
    if (activeId_.empty()) {
        return true;
    }
    SpriteEditorModule* module = findMutable(activeId_);
    if (module == nullptr) {
        return fail(error, "active sprite editor module was not found");
    }
    return module->revert(provider, error);
}

SpriteSheetDataProvider::SpriteSheetDataProvider(EditorSpriteEditor& editor) : editor_(&editor) {}

bool SpriteSheetDataProvider::initialize(std::string* error) {
    if (editor_ == nullptr || !editor_->isOpen()) {
        return fail(error, "sprite editor data provider has no open document");
    }
    return true;
}

SpriteImportMode SpriteSheetDataProvider::importMode() const noexcept {
    if (editor_ == nullptr || !editor_->isOpen()) {
        return SpriteImportMode::None;
    }
    return editor_->document().sprites.size() > 1U ? SpriteImportMode::Multiple
                                                   : SpriteImportMode::Single;
}

float SpriteSheetDataProvider::pixelsPerUnit() const noexcept {
    return editor_ != nullptr && editor_->isOpen() ? editor_->document().pixelsPerUnit : 0.0F;
}

std::uint32_t SpriteSheetDataProvider::textureWidth() const noexcept {
    return editor_ != nullptr && editor_->isOpen() ? editor_->document().textureWidth : 0U;
}

std::uint32_t SpriteSheetDataProvider::textureHeight() const noexcept {
    return editor_ != nullptr && editor_->isOpen() ? editor_->document().textureHeight : 0U;
}

std::span<const SpriteSheetEntry> SpriteSheetDataProvider::spriteRects() const noexcept {
    if (editor_ == nullptr || !editor_->isOpen()) {
        return {};
    }
    return editor_->document().sprites;
}

bool SpriteSheetDataProvider::setSpriteRects(std::span<const SpriteSheetEntry> rects,
                                             std::string* error) {
    if (!initialize(error)) {
        return false;
    }
    SpriteSheetDocument next = editor_->document();
    next.sprites.assign(rects.begin(), rects.end());
    if (!next.validate(error)) {
        return false;
    }
    editor_->document() = std::move(next);
    editor_->invalidateAtlasLayout();
    return true;
}

std::span<const SpriteSecondaryTexture>
SpriteSheetDataProvider::secondaryTextures() const noexcept {
    if (editor_ == nullptr || !editor_->isOpen()) {
        return {};
    }
    return editor_->document().secondaryTextures;
}

bool SpriteSheetDataProvider::setSecondaryTextures(
    const std::span<const SpriteSecondaryTexture> textures, std::string* error) {
    if (!initialize(error)) {
        return false;
    }
    std::vector<SpriteSecondaryTexture> next(textures.begin(), textures.end());
    return editor_->setSecondaryTextures(std::move(next), error);
}

std::span<const SpriteBone>
SpriteSheetDataProvider::spriteBones(const std::string_view spriteId) const noexcept {
    if (editor_ == nullptr || !editor_->isOpen()) {
        return {};
    }
    const SpriteSheetEntry* entry = editor_->document().find(spriteId);
    return entry == nullptr ? std::span<const SpriteBone>{} : entry->bones;
}

bool SpriteSheetDataProvider::setSpriteBones(const std::string_view spriteId,
                                             const std::span<const SpriteBone> bones,
                                             std::string* error) {
    if (!initialize(error)) {
        return false;
    }
    std::vector<SpriteBone> next(bones.begin(), bones.end());
    return editor_->setBones(spriteId, std::move(next), error);
}

const SpriteAtlasSettings& SpriteSheetDataProvider::atlasSettings() const noexcept {
    static const SpriteAtlasSettings defaults{};
    return editor_ == nullptr ? defaults : editor_->atlasSettings();
}

bool SpriteSheetDataProvider::setAtlasSettings(SpriteAtlasSettings settings, std::string* error) {
    if (!initialize(error)) {
        return false;
    }
    return editor_->setAtlasSettings(settings, error);
}

const SpriteAtlasLayout& SpriteSheetDataProvider::atlasLayout() const noexcept {
    static const SpriteAtlasLayout empty{};
    return editor_ == nullptr ? empty : editor_->atlasLayout();
}

bool SpriteSheetDataProvider::rebuildAtlas(std::string* error) {
    if (!initialize(error)) {
        return false;
    }
    return editor_->rebuildAtlas(error);
}

bool SpriteSheetDataProvider::apply(std::string* error) {
    if (!initialize(error)) {
        return false;
    }
    return editor_->apply();
}

bool SpriteSheetDataProvider::revert(std::string* error) {
    if (!initialize(error)) {
        return false;
    }
    return editor_->revert(error);
}

bool SpriteSheetDataProvider::hasDataProvider(const std::string_view id) const noexcept {
    return id == kSpriteSheetDataProviderId || id == kSpriteSecondaryTextureDataProviderId ||
           id == kSpriteBoneDataProviderId || id == kSpriteAtlasDataProviderId ||
           id == kEditorDataProviderId;
}

void* SpriteSheetDataProvider::dataProvider(const std::string_view id) noexcept {
    if (id == kSpriteSheetDataProviderId) {
        return static_cast<SpriteEditorDataProvider*>(this);
    }
    if (id == kSpriteSecondaryTextureDataProviderId) {
        return static_cast<SpriteSecondaryTextureDataProvider*>(this);
    }
    if (id == kSpriteBoneDataProviderId) {
        return static_cast<SpriteBoneDataProvider*>(this);
    }
    if (id == kSpriteAtlasDataProviderId) {
        return static_cast<SpriteAtlasDataProvider*>(this);
    }
    return id == kEditorDataProviderId ? editor_ : nullptr;
}

const void* SpriteSheetDataProvider::dataProvider(const std::string_view id) const noexcept {
    if (id == kSpriteSheetDataProviderId) {
        return static_cast<const SpriteEditorDataProvider*>(this);
    }
    if (id == kSpriteSecondaryTextureDataProviderId) {
        return static_cast<const SpriteSecondaryTextureDataProvider*>(this);
    }
    if (id == kSpriteBoneDataProviderId) {
        return static_cast<const SpriteBoneDataProvider*>(this);
    }
    if (id == kSpriteAtlasDataProviderId) {
        return static_cast<const SpriteAtlasDataProvider*>(this);
    }
    return id == kEditorDataProviderId ? editor_ : nullptr;
}

EditorSpriteEditor& SpriteSheetDataProvider::editor() noexcept { return *editor_; }

const EditorSpriteEditor& SpriteSheetDataProvider::editor() const noexcept { return *editor_; }

} // namespace hbn::editor
