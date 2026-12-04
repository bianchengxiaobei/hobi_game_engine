#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace hbn::l10n {

inline constexpr std::string_view kDefaultLocale = "zh-Hans";

struct LocaleInfo {
    std::string tag;
    std::string name;
    std::vector<std::string> fallbacks;
    std::vector<std::string> fonts;
};

struct Catalog {
    std::string defaultLocale = std::string(kDefaultLocale);
    std::vector<LocaleInfo> locales;

    const LocaleInfo* find(std::string_view tag) const noexcept;
};

struct TranslationTable {
    std::string locale;
    std::unordered_map<std::string, std::string> entries;

    const std::string* find(std::string_view key) const noexcept;
};

/// Metadata from a language pack's locale.json. `root` is relative to the pack
/// directory and defaults to "assets".
struct LocaleManifest {
    int schema = 1;
    std::string tag;
    std::string name;
    std::string version;
    std::string engine;
    std::string fallback;
    std::string package;
    std::string root = "assets";
    std::vector<std::string> fonts;
};

/// Parsers leave out unchanged on failure and clear error on success.
bool parseCatalog(std::string_view json, Catalog& out, std::string* error = nullptr);
bool parseLocaleManifest(std::string_view json, LocaleManifest& out, std::string* error = nullptr);
/// Reads locale.default from a packaged package.json.
bool parsePackageDefaultLocale(std::string_view json, std::string& out,
                               std::string* error = nullptr);
bool parseTranslationTable(std::string_view locale, std::string_view json, TranslationTable& out,
                           std::string* error = nullptr);

/// Stable UTF-8 JSON serialization with sorted translation keys.
std::string serializeCatalog(const Catalog& catalog);
std::string serializeTranslationTable(const TranslationTable& table);

struct LocaleArgument {
    std::string_view name;
    std::string_view value;
};

enum class PlaceholderIssue : std::uint8_t {
    MissingInTarget = 0,
    ExtraInTarget,
};

struct PlaceholderMismatch {
    std::string key;
    std::string placeholder;
    PlaceholderIssue issue = PlaceholderIssue::MissingInTarget;
};

/// Compares normalized placeholders for keys present in both tables.
bool validatePlaceholders(const TranslationTable& reference, const TranslationTable& target,
                          std::vector<PlaceholderMismatch>& mismatches);

struct MissingKey {
    std::string locale;
    std::string key;

    friend bool operator==(const MissingKey&, const MissingKey&) noexcept = default;
};

struct MissingKeyHash {
    std::size_t operator()(const MissingKey& value) const noexcept;
};

using MissingKeySet = std::unordered_set<MissingKey, MissingKeyHash>;

/// Main-thread only. Tables are owned by the service; translate returns a copy
/// and resolves through fallbackChain() before returning the key unchanged.
class LocalizationService {
  public:
    LocalizationService();
    ~LocalizationService();

    LocalizationService(const LocalizationService&) = delete;
    LocalizationService& operator=(const LocalizationService&) = delete;
    LocalizationService(LocalizationService&&) = delete;
    LocalizationService& operator=(LocalizationService&&) = delete;

    bool loadCatalog(std::string_view json, std::string* error = nullptr);
    bool loadTable(std::string_view locale, std::string_view json, std::string* error = nullptr);
    bool setLocale(std::string_view locale, std::string* error = nullptr);

    std::string_view locale() const noexcept;
    const Catalog& catalog() const noexcept;
    std::span<const std::string> fallbackChain() const noexcept;

    bool has(std::string_view locale, std::string_view key) const;
    const TranslationTable* table(std::string_view locale) const noexcept;

    std::string translate(std::string_view key) const;
    /// Arguments must outlive the call. Missing arguments keep the placeholder
    /// text and are reported once per locale/key/placeholder.
    std::string translate(std::string_view key, std::span<const LocaleArgument> arguments) const;
    const MissingKeySet& missingKeys() const noexcept;

  private:
    void rebuildFallbackChain();
    std::string formatTranslation(std::string_view text, std::string_view key,
                                  std::span<const LocaleArgument> arguments) const;

    Catalog catalog_;
    std::unordered_map<std::string, TranslationTable> tables_;
    std::string locale_ = std::string(kDefaultLocale);
    std::vector<std::string> fallbackChain_;
    mutable MissingKeySet missingKeys_;
    mutable std::unordered_set<std::string> missingArguments_;
};

} // namespace hbn::l10n