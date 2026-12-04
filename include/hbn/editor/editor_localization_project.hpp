#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

enum class LocalizationStatus : std::uint8_t {
    Translated,
    Missing,
    Extra,
    PlaceholderMismatch,
};

struct LocalizationLocale {
    std::string tag;
    std::string name;
    std::vector<std::string> fallbacks;
    std::vector<std::string> fonts;
    bool isDefault = false;
};

struct LocalizationRow {
    std::string key;
    std::vector<std::string> values;
    std::vector<LocalizationStatus> statuses;
    bool usedInRml = true;
};

struct LocalizationValidation {
    std::size_t missing = 0;
    std::size_t extra = 0;
    std::size_t placeholderMismatches = 0;
    std::size_t unusedKeys = 0;
    bool usageScanned = false;
};

enum class LocalizationResourceType : std::uint8_t {
    Image,
    Font,
    Audio,
    Timeline,
};

enum class LocalizationResourceStatus : std::uint8_t {
    Ok,
    Missing,
    Fallback,
    UnknownType,
    MissingDefault,
};

struct LocalizationResourceRow {
    std::string address;
    LocalizationResourceType type = LocalizationResourceType::Image;
    std::string typeName;
    std::string defaultSource;
    std::vector<std::string> sources;
    std::vector<LocalizationResourceStatus> statuses;
};

struct LocalizationResourceValidation {
    std::size_t missingDefaults = 0;
    std::size_t missingSources = 0;
    std::size_t fallbackSources = 0;
    std::size_t unknownTypes = 0;
    std::size_t missingAddresses = 0;
};

struct LocalizationBuildOptions {
    std::string toolPath = "hbn_lang_pack";
    std::string basePackage;
    std::string outputRoot;
    std::string sourceRoot;
    std::string catalogFile;
    std::string target = "windows";
    std::string package;
    std::string name;
    std::string version;
    std::string engine;
    std::string fallback;
    std::string baseUrl;
    int jobs = 1;
    bool force = true;
};

using LocalizationAddressLookup = std::function<bool(std::string_view address)>;

/// Main-thread localization project backed by `localization/catalog.json` and
/// `localization/<locale>.json`. Rows are sorted by key; pointers/spans returned
/// from the project are invalidated by the next mutation.
class LocalizationProject {
  public:
    LocalizationProject();
    ~LocalizationProject();

    LocalizationProject(const LocalizationProject&) = delete;
    LocalizationProject& operator=(const LocalizationProject&) = delete;
    LocalizationProject(LocalizationProject&&) = delete;
    LocalizationProject& operator=(LocalizationProject&&) = delete;

    bool load(std::string_view directory, std::string* error = nullptr);
    void clear();

    [[nodiscard]] bool loaded() const noexcept;
    [[nodiscard]] std::string_view directory() const noexcept;
    [[nodiscard]] std::string_view defaultLocale() const noexcept;
    [[nodiscard]] std::span<const LocalizationLocale> locales() const noexcept;
    [[nodiscard]] std::span<const LocalizationRow> rows() const noexcept;
    [[nodiscard]] const LocalizationRow* findRow(std::string_view key) const noexcept;
    [[nodiscard]] const std::string* value(std::string_view key,
                                           std::string_view locale) const noexcept;

    bool setValue(std::string_view key, std::string_view locale, std::string_view value,
                  std::string* error = nullptr);
    bool setRowValues(std::string_view key, std::span<const std::string> values,
                      std::string* error = nullptr);
    bool addKey(std::string_view key, std::string* error = nullptr);
    bool removeKey(std::string_view key, std::string* error = nullptr);
    bool renameKey(std::string_view key, std::string_view newKey, std::string* error = nullptr);
    bool copyDefaultTo(std::string_view locale, std::string* error = nullptr);

    bool save(std::string* error = nullptr);
    bool scanRmlUsage(std::string_view root, std::string* error = nullptr);
    bool validate(LocalizationValidation& validation) const;

    bool loadResources(std::string_view sourceRoot, std::string* error = nullptr);
    bool saveResources(std::string* error = nullptr);
    [[nodiscard]] std::span<const LocalizationResourceRow> resources() const noexcept;
    [[nodiscard]] bool resourcesLoaded() const noexcept;
    bool validateResources(LocalizationResourceValidation& validation,
                           const LocalizationAddressLookup& addressExists = {}) const;
    [[nodiscard]] std::string buildCommand(std::string_view locale,
                                           const LocalizationBuildOptions& options,
                                           std::string* error = nullptr) const;

    [[nodiscard]] bool dirty() const noexcept;
    [[nodiscard]] bool usageScanned() const noexcept;
    [[nodiscard]] bool canUndo() const noexcept;
    [[nodiscard]] bool canRedo() const noexcept;
    bool undo();
    bool redo();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor