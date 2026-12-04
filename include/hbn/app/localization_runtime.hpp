#pragma once

#include <functional>
#include <string>
#include <string_view>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/language_pack.hpp>
#include <hbn/l10n/localization.hpp>

namespace hbn::app {

// Optional pause/resume hooks run around a locale switch. Timeline state is
// normally saved by reloadTimeline; the timeline hooks are for callers that
// also need to pause playback while the switch is in progress.
struct LocaleSwitchCallbacks {
    std::function<void()> pauseAudio;
    std::function<void()> resumeAudio;
    std::function<void()> onLocaleChanged;
    std::function<bool(std::string*)> reloadUi;
    std::function<bool(std::string*)> reloadTimeline;
    std::function<void()> pauseInput;
    std::function<void()> resumeInput;
    std::function<void()> pauseTimeline;
    std::function<void()> resumeTimeline;
};

struct LanguagePackState {
    std::string locale;
    bool installed = false;
    bool active = false;
    std::string error;
};

// Optional automatic installation source for missing locales. install may be
// supplied to use a custom downloader; otherwise remoteBaseUrl is expanded with
// {locale} and installed through asset::installLanguagePackFromUrl.
struct LanguagePackInstallSource {
    std::string languagesRoot;
    std::string remoteBaseUrl;
    asset::LanguagePackInstallOptions installOptions;
    std::function<bool(std::string_view locale, asset::LanguagePackMount& mount,
                       std::string* error)>
        install;
};

// Main-thread locale switch orchestrator. It changes AssetService and
// LocalizationService state, invokes UI/Timeline reload callbacks, and restores
// the previous asset/text state if any step fails. The runtime does not
// download or install language packs unless a LanguagePackInstallSource is set.
class LocalizationRuntime {
  public:
    LocalizationRuntime();
    ~LocalizationRuntime();

    LocalizationRuntime(const LocalizationRuntime&) = delete;
    LocalizationRuntime& operator=(const LocalizationRuntime&) = delete;
    LocalizationRuntime(LocalizationRuntime&&) = delete;
    LocalizationRuntime& operator=(LocalizationRuntime&&) = delete;

    bool initialize(asset::AssetService& assets, l10n::LocalizationService& text,
                    LocaleSwitchCallbacks callbacks, std::string* error = nullptr);
    bool setLanguagePackInstallSource(LanguagePackInstallSource source,
                                      std::string* error = nullptr);
    bool setLocale(std::string_view tag, std::string* error = nullptr);

    const LanguagePackState& state() const noexcept;

  private:
    bool isInstalled(std::string_view locale) const noexcept;
    bool installLocale(std::string_view locale, asset::LanguagePackMount& mount,
                       std::string* error);
    void mountInstalledPacks();
    bool loadTable(const asset::LanguagePackInfo& info, std::string* error);
    bool loadInstalledTables(std::string* error);
    bool loadTargetTable(std::string_view locale, std::string* error);
    void pause();
    void resume();
    void restore(std::string_view assetsPack, std::string_view textLocale);

    asset::AssetService* assets_ = nullptr;
    l10n::LocalizationService* text_ = nullptr;
    LocaleSwitchCallbacks callbacks_;
    LanguagePackInstallSource installSource_;
    LanguagePackState state_;
};

} // namespace hbn::app