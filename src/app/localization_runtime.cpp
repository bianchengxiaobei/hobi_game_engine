#include <hbn/app/localization_runtime.hpp>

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
    state_ = {};
    state_.locale = std::string(text.locale());
    state_.installed = isInstalled(state_.locale);
    state_.active = state_.installed &&
                    assets.activeLanguagePack() ==
                        (state_.locale == defaultLocale(text) ? std::string_view{} : state_.locale);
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
    if (!isInstalled(locale)) {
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

    pause();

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