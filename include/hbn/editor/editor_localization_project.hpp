#pragma once

#include <cstddef>
#include <cstdint>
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