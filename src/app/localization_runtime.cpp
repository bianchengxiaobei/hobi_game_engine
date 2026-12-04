#include <hbn/app/localization_runtime.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

namespace hbn::app {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::string defaultLocale(const l10n::LocalizationService& text) {
    const std::string& locale = text.catalog().defaultLocale;
    return locale.empty() ? std::string(l10n::kDefaultLocale) : locale;
}

std::string expandLocaleUrl(std::string_view pattern, std::string_view locale) {
    constexpr std::string_view kPlaceholder = "{locale}";
    std::string result;
    std::size_t offset = 0;
    while (true) {
        const std::size_t next = pattern.find(kPlaceholder, offset);
        if (next == std::string_view::npos) {
            result.append(pattern.substr(offset));
            return result;
        }
        result.append(pattern.substr(offset, next - offset));
        result.append(locale);
        offset = next + kPlaceholder.size();
    }
}

} // namespace

LocalizationRuntime::LocalizationRuntime() = default;
LocalizationRuntime::~LocalizationRuntime() = default;

bool LocalizationRuntime::initialize(asset::AssetService& assets, l10n::LocalizationService& text,
                                     LocaleSwitchCallbacks callbacks, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (assets_ != nullptr || text_ != nullptr) {
        return fail(error, "localization runtime is already initialized");
    }
    if (!assets.initialized()) {
        return fail(error, "asset service is not initialized");
    }
    assets_ = &assets;
    text_ = &text;
    callbacks_ = std::move(callbacks);
    mountInstalledPacks();
    if (!loadInstalledTables(error)) {
        assets_ = nullptr;
        text_ = nullptr;
        callbacks_ = {};
        return false;
    }
    state_ = {};
    state_.locale = std::string(text.locale());
    state_.installed = isInstalled(state_.locale);
    state_.active = state_.installed &&
                    assets.activeLanguagePack() ==
                        (state_.locale == defaultLocale(text) ? std::string_view{} : state_.locale);
    return true;
}

bool LocalizationRuntime::setLanguagePackInstallSource(LanguagePackInstallSource source,
                                                       std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (source.remoteBaseUrl.empty() && !source.install && source.languagesRoot.empty()) {
        installSource_ = std::move(source);
        return true;
    }
    if (!source.remoteBaseUrl.empty() && source.languagesRoot.empty()) {
        return fail(error, "language pack install destination is required");
    }
    installSource_ = std::move(source);
    mountInstalledPacks();
    return loadInstalledTables(error);
}

void LocalizationRuntime::mountInstalledPacks() {
    if (assets_ == nullptr || installSource_.languagesRoot.empty()) {
        return;
    }
    const std::array<asset::LanguagePackRoot, 1> roots{
        {installSource_.languagesRoot, asset::LanguagePackSource::UserData}};
    const asset::LanguagePackScanResult scan = asset::scanLanguagePacks(roots);
    for (const asset::LanguagePackInfo& info : scan.installed) {
        if (isInstalled(info.locale)) {
            continue;
        }
        std::string ignored;
        assets_->mountLanguagePack(info.mount(), &ignored);
    }
}

bool LocalizationRuntime::loadTable(const asset::LanguagePackInfo& info, std::string* error) {
    if (text_ == nullptr) {
        return true;
    }

    std::ifstream file(std::filesystem::path(info.path) / "l10n.json", std::ios::binary);
    if (!file) {
        return fail(error, "cannot open translation table for locale: " + std::string(info.locale));
    }
    std::string json{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    std::string tableError;
    if (!text_->loadTable(info.locale, json, &tableError)) {
        return fail(error,
                    "invalid translation table for locale '" + info.locale + "': " + tableError);
    }
    return true;
}

bool LocalizationRuntime::loadTargetTable(const std::string_view locale, std::string* error) {
    if (text_ == nullptr || installSource_.languagesRoot.empty()) {
        return true;
    }

    const std::array<asset::LanguagePackRoot, 1> roots{
        {installSource_.languagesRoot, asset::LanguagePackSource::UserData}};
    const asset::LanguagePackScanResult scan = asset::scanLanguagePacks(roots);
    const asset::LanguagePackInfo* info = scan.find(locale);
    return info == nullptr ? true : loadTable(*info, error);
}

bool LocalizationRuntime::loadInstalledTables(std::string* error) {
    if (text_ == nullptr || installSource_.languagesRoot.empty()) {
        return true;
    }

    const std::array<asset::LanguagePackRoot, 1> roots{
        {installSource_.languagesRoot, asset::LanguagePackSource::UserData}};
    const asset::LanguagePackScanResult scan = asset::scanLanguagePacks(roots);
    for (const asset::LanguagePackInfo& info : scan.installed) {
        if (!loadTable(info, error)) {
            return false;
        }
    }
    return true;
}

bool LocalizationRuntime::installLocale(const std::string_view locale,
                                        asset::LanguagePackMount& mount, std::string* error) {
    if (installSource_.install) {
        if (!installSource_.install(locale, mount, error)) {
            return false;
        }
        if (mount.locale != locale) {
            return fail(error, "language pack installer returned the wrong locale");
        }
        return true;
    }
    if (installSource_.remoteBaseUrl.empty() || installSource_.languagesRoot.empty()) {
        return fail(error, "language pack is not installed and no download source is configured");
    }

    asset::LanguagePackInstallResult result;
    std::string installError;
    if (!asset::installLanguagePackFromUrl(expandLocaleUrl(installSource_.remoteBaseUrl, locale),
                                           installSource_.languagesRoot,
                                           installSource_.installOptions, &result, &installError)) {
        return fail(error, installError.empty() ? "language pack download failed" : installError);
    }

    const std::array<asset::LanguagePackRoot, 1> roots{
        {installSource_.languagesRoot, asset::LanguagePackSource::UserData}};
    const asset::LanguagePackScanResult scan = asset::scanLanguagePacks(roots);
    const asset::LanguagePackInfo* info = scan.find(locale);
    if (info == nullptr) {
        return fail(error, "downloaded language pack is not installed: " + std::string(locale));
    }
    mount = info->mount();
    return true;
}

bool LocalizationRuntime::isInstalled(const std::string_view locale) const noexcept {
    if (assets_ == nullptr || text_ == nullptr) {
        return false;
    }
    if (locale == defaultLocale(*text_)) {
        return true;
    }
    for (const asset::LanguagePackMount& mount : assets_->mountedLanguagePacks()) {
        if (mount.locale == locale) {
            return true;
        }
    }
    return false;
}

void LocalizationRuntime::pause() {
    if (callbacks_.pauseInput) {
        callbacks_.pauseInput();
    }
    if (callbacks_.pauseAudio) {
        callbacks_.pauseAudio();
    }
    if (callbacks_.pauseTimeline) {
        callbacks_.pauseTimeline();
    }
}

void LocalizationRuntime::resume() {
    if (callbacks_.resumeTimeline) {
        callbacks_.resumeTimeline();
    }
    if (callbacks_.resumeAudio) {
        callbacks_.resumeAudio();
    }
    if (callbacks_.resumeInput) {
        callbacks_.resumeInput();
    }
}

void LocalizationRuntime::restore(const std::string_view assetsPack,
                                  const std::string_view textLocale) {
    if (assets_ == nullptr || text_ == nullptr) {
        return;
    }
    assets_->setActiveLanguagePack(assetsPack);
    text_->setLocale(textLocale);
    std::string ignored;
    if (callbacks_.reloadUi) {
        callbacks_.reloadUi(&ignored);
    }
    if (callbacks_.reloadTimeline) {
        callbacks_.reloadTimeline(&ignored);
    }
    if (callbacks_.onLocaleChanged) {
        callbacks_.onLocaleChanged();
    }
}

bool LocalizationRuntime::setLocale(const std::string_view tag, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (assets_ == nullptr || text_ == nullptr) {
        return fail(error, "localization runtime is not initialized");
    }

    const std::string locale = tag.empty() ? defaultLocale(*text_) : std::string(tag);
    const bool targetInstalled = isInstalled(locale);
    if (!targetInstalled && !installSource_.install && installSource_.remoteBaseUrl.empty()) {
        const std::string message = "language pack is not installed: " + locale;
        state_ = {};
        state_.locale = locale;
        state_.error = message;
        return fail(error, message);
    }

    const std::string previousLocale(text_->locale());
    const std::string previousPack(assets_->activeLanguagePack());
    const bool targetIsBase = locale == defaultLocale(*text_);
    const std::string targetPack = targetIsBase ? std::string{} : locale;

    if (targetInstalled && !targetIsBase) {
        std::string tableError;
        if (!loadTargetTable(locale, &tableError)) {
            state_ = {};
            state_.locale = locale;
            state_.error = tableError;
            return fail(error, tableError);
        }
    }

    if (!targetInstalled) {
        pause();
        asset::LanguagePackMount mount;
        std::string installError;
        if (!installLocale(locale, mount, &installError)) {
            state_ = {};
            state_.locale = locale;
            state_.error = installError;
            resume();
            return fail(error, installError);
        }
        if (!isInstalled(locale)) {
            if (!assets_->mountLanguagePack(mount, &installError)) {
                state_ = {};
                state_.locale = locale;
                state_.error = installError;
                resume();
                return fail(error, installError);
            }
        }
        if (!targetIsBase) {
            std::string tableError;
            if (!loadTargetTable(locale, &tableError)) {
                state_ = {};
                state_.locale = locale;
                state_.error = tableError;
                resume();
                return fail(error, tableError);
            }
        }
    } else {
        pause();
    }

    const auto rollback = [&](std::string message) {
        restore(previousPack, previousLocale);
        state_ = {};
        state_.locale = previousLocale;
        state_.installed = isInstalled(previousLocale);
        state_.active = assets_->activeLanguagePack() == previousPack;
        state_.error = message;
        if (error != nullptr) {
            *error = message;
        }
        resume();
        return false;
    };

    if (!assets_->setActiveLanguagePack(targetPack)) {
        return rollback("could not activate language pack: " + locale);
    }

    std::string localError;
    if (!text_->setLocale(locale, &localError)) {
        return rollback(localError.empty() ? "could not set localization locale: " + locale
                                           : localError);
    }

    if (callbacks_.reloadUi && !callbacks_.reloadUi(&localError)) {
        return rollback(localError.empty() ? "UI reload failed for locale: " + locale : localError);
    }
    if (callbacks_.reloadTimeline && !callbacks_.reloadTimeline(&localError)) {
        return rollback(localError.empty() ? "Timeline reload failed for locale: " + locale
                                           : localError);
    }
    if (callbacks_.onLocaleChanged) {
        callbacks_.onLocaleChanged();
    }

    state_ = {};
    state_.locale = locale;
    state_.installed = true;
    state_.active = true;
    resume();
    return true;
}

const LanguagePackState& LocalizationRuntime::state() const noexcept { return state_; }

} // namespace hbn::app