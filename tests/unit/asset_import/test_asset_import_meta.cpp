#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

#include <hbn/asset_import/asset_import.hpp>

namespace {

using hbn::asset_import::MetaDocument;
using hbn::asset_import::SourceRecord;
using hbn::asset_import::SourceScanOptions;
using hbn::asset_import::SourceScanResult;
using hbn::asset_import::SourceState;

constexpr std::string_view kEmptySha256 =
    "sha256:e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";

class TempDirectory {
  public:
    TempDirectory() {
        static std::atomic<std::uint64_t> counter{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
                ("hbn_asset_import_meta_" + std::to_string(stamp) + "_" +
                 std::to_string(counter.fetch_add(1)));
        std::filesystem::create_directories(path_);
    }

    ~TempDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

  private:
    std::filesystem::path path_;
};

void WriteText(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::string ValidMetaText() {
    return R"({
  "version": 1,
  "sourceGuid": "0123456789abcdef0123456789abcdef",
  "importer": "texture",
  "importerVersion": 3,
  "sourceHash": "sha256:e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
  "settingsHash": "sha256:0000000000000000000000000000000000000000000000000000000000000000",
  "settings": { "target": "windows" },
  "assets": [
    {
      "guid": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
      "type": "TextureAsset",
      "role": "texture",
      "localId": "texture"
    }
  ],
  "dependencies": ["11111111111111111111111111111111"],
  "customField": { "preserve": true }
})";
}

const SourceRecord* FindRecord(const SourceScanResult& result, std::string_view path) {
    for (const SourceRecord& record : result.sources) {
        if (record.path == path) {
            return &record;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("asset import source state names are stable") {
    CHECK(hbn::asset_import::sourceStateName(SourceState::NotImported) == "not-imported");
    CHECK(hbn::asset_import::sourceStateName(SourceState::UpToDate) == "up-to-date");
    CHECK(hbn::asset_import::sourceStateName(SourceState::Outdated) == "outdated");
    CHECK(hbn::asset_import::sourceStateName(SourceState::Failed) == "failed");
    CHECK(hbn::asset_import::sourceStateName(SourceState::Unsupported) == "unsupported");
    CHECK(hbn::asset_import::metaPathForSource("Assets/Texture.png") ==
          "Assets/Texture.png.parcelmeta");
}

TEST_CASE("asset import scans source states") {
    if (!hbn::asset_import::capabilities().sourceScan) {
        return;
    }

    TempDirectory temp;
    const std::filesystem::path assets = temp.path() / "Assets";
    std::filesystem::create_directories(assets);
    WriteText(assets / "NotImported.png", "");
    WriteText(assets / "UpToDate.png", "");
    WriteText(assets / "Outdated.png", "changed");
    WriteText(assets / "Failed.png", "");
    WriteText(assets / "Unsupported.xyz", "");

    std::string error;
    REQUIRE(hbn::asset_import::writeMetaFile((assets / "UpToDate.png.parcelmeta").string(),
                                             ValidMetaText(), &error));
    REQUIRE(error.empty());
    REQUIRE(hbn::asset_import::writeMetaFile((assets / "Outdated.png.parcelmeta").string(),
                                             ValidMetaText(), &error));
    REQUIRE(error.empty());
    WriteText(assets / "Failed.png.parcelmeta", "{");

    SourceScanOptions options;
    options.projectRoot = temp.path().string();
    options.sourceRoot = "Assets";
    const SourceScanResult result = hbn::asset_import::scanSources(options);
    REQUIRE(result.ok());
    REQUIRE(result.sources.size() == 5);

    const SourceRecord* not_imported = FindRecord(result, "Assets/NotImported.png");
    const SourceRecord* up_to_date = FindRecord(result, "Assets/UpToDate.png");
    const SourceRecord* outdated = FindRecord(result, "Assets/Outdated.png");
    const SourceRecord* failed = FindRecord(result, "Assets/Failed.png");
    const SourceRecord* unsupported = FindRecord(result, "Assets/Unsupported.xyz");
    REQUIRE(not_imported != nullptr);
    REQUIRE(up_to_date != nullptr);
    REQUIRE(outdated != nullptr);
    REQUIRE(failed != nullptr);
    REQUIRE(unsupported != nullptr);

    CHECK(not_imported->state == SourceState::NotImported);
    CHECK(up_to_date->state == SourceState::UpToDate);
    CHECK(outdated->state == SourceState::Outdated);
    CHECK(failed->state == SourceState::Failed);
    CHECK(unsupported->state == SourceState::Unsupported);
    CHECK(up_to_date->sourceHash == kEmptySha256);
    CHECK(outdated->recordedSourceHash == kEmptySha256);
    CHECK_FALSE(failed->error.empty());
    CHECK(unsupported->importer.empty());
    CHECK(not_imported->metaPath == "Assets/NotImported.png.parcelmeta");

    options.includeUnsupported = false;
    const SourceScanResult supported = hbn::asset_import::scanSources(options);
    REQUIRE(supported.ok());
    CHECK(supported.sources.size() == 4);
    CHECK(FindRecord(supported, "Assets/Unsupported.xyz") == nullptr);
}

TEST_CASE("asset import reads and writes raw parcelmeta") {
    if (!hbn::asset_import::capabilities().sourceScan) {
        return;
    }

    TempDirectory temp;
    const std::filesystem::path meta_path = temp.path() / "Nested" / "Texture.png.parcelmeta";
    const std::string text = ValidMetaText();
    std::string error;
    REQUIRE(hbn::asset_import::writeMetaFile(meta_path.string(), text, &error));
    CHECK(error.empty());

    const MetaDocument document = hbn::asset_import::readMetaFile(meta_path.string());
    CHECK(document.summary.exists);
    CHECK(document.summary.valid);
    CHECK(document.text == text);
    CHECK(document.text.find("\"customField\"") != std::string::npos);
    CHECK(document.summary.version == 1);
    CHECK(document.summary.sourceGuid == "0123456789abcdef0123456789abcdef");
    CHECK(document.summary.importer == "texture");
    CHECK(document.summary.importerVersion == 3);
    CHECK(document.summary.sourceHash == kEmptySha256);
    REQUIRE(document.summary.assets.size() == 1);
    CHECK(document.summary.assets[0].guid == "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    REQUIRE(document.summary.dependencies.size() == 1);
    CHECK(document.summary.dependencies[0] == "11111111111111111111111111111111");

    const MetaDocument missing =
        hbn::asset_import::readMetaFile((temp.path() / "Missing.parcelmeta").string());
    CHECK_FALSE(missing.summary.exists);
    CHECK_FALSE(missing.summary.valid);
    CHECK(missing.summary.error.empty());

    const std::filesystem::path invalid_path = temp.path() / "Invalid.parcelmeta";
    WriteText(invalid_path, "{");
    const MetaDocument invalid = hbn::asset_import::readMetaFile(invalid_path.string());
    CHECK(invalid.summary.exists);
    CHECK_FALSE(invalid.summary.valid);
    CHECK_FALSE(invalid.summary.error.empty());
    CHECK(invalid.text == "{");

    const std::filesystem::path bad_path = temp.path() / "Bad.parcelmeta";
    CHECK_FALSE(hbn::asset_import::writeMetaFile(bad_path.string(), "{", &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(std::filesystem::exists(bad_path));
}

TEST_CASE("asset import meta reports the stub backend") {
    if (hbn::asset_import::capabilities().sourceScan) {
        return;
    }

    const MetaDocument document = hbn::asset_import::readMetaFile("Missing.parcelmeta");
    CHECK_FALSE(document.summary.exists);
    CHECK_FALSE(document.summary.error.empty());

    SourceScanOptions options;
    options.projectRoot = ".";
    options.sourceRoot = "Assets";
    CHECK_FALSE(hbn::asset_import::scanSources(options).ok());

    std::string error;
    CHECK_FALSE(hbn::asset_import::writeMetaFile("Missing.parcelmeta", "{}", &error));
    CHECK_FALSE(error.empty());
}
