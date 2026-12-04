#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <hbn/asset_import/asset_import.hpp>

namespace {

using hbn::asset_import::DependencyGraph;
using hbn::asset_import::ImportOptions;
using hbn::asset_import::ImportSummary;
using hbn::asset_import::SourceDependencies;

class TempDirectory {
  public:
    TempDirectory() {
        static std::atomic<std::uint64_t> counter{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
                ("hbn_asset_import_graph_" + std::to_string(stamp) + "_" +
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

bool Contains(const std::vector<std::string>& values, std::string_view value) {
    for (const std::string& item : values) {
        if (item == value) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("dependency graph resolves direct and transitive source edges") {
    SourceDependencies a;
    a.source = "Assets/A.txt";
    a.outputs = {"guid-a"};
    a.dependencies = {"guid-b"};

    SourceDependencies b;
    b.source = "Assets/B.txt";
    b.outputs = {"guid-b"};
    b.dependencies = {"guid-c"};

    SourceDependencies c;
    c.source = "Assets/C.txt";
    c.outputs = {"guid-c"};

    const DependencyGraph graph = hbn::asset_import::buildDependencyGraph({a, b, c});
    REQUIRE(graph.ok());
    CHECK_FALSE(graph.hasCycles());
    REQUIRE(graph.sources.size() == 3);
    CHECK(graph.sources[0] == "Assets/A.txt");
    CHECK(graph.sources[1] == "Assets/B.txt");
    CHECK(graph.sources[2] == "Assets/C.txt");

    const std::vector<std::string> direct_a =
        hbn::asset_import::directDependencies(graph, "Assets/A.txt");
    REQUIRE(direct_a.size() == 1);
    CHECK(direct_a[0] == "Assets/B.txt");

    const std::vector<std::string> transitive_a =
        hbn::asset_import::transitiveDependencies(graph, "Assets/A.txt");
    REQUIRE(transitive_a.size() == 2);
    CHECK(transitive_a[0] == "Assets/B.txt");
    CHECK(transitive_a[1] == "Assets/C.txt");

    const std::vector<std::string> affected_c =
        hbn::asset_import::affectedSources(graph, "Assets/C.txt");
    REQUIRE(affected_c.size() == 2);
    CHECK(affected_c[0] == "Assets/A.txt");
    CHECK(affected_c[1] == "Assets/B.txt");
    CHECK(hbn::asset_import::affectedSources(graph, "Assets/A.txt").empty());
    CHECK(graph.unresolved.empty());
}

TEST_CASE("dependency graph detects cycles and self loops") {
    SourceDependencies a;
    a.source = "Assets/A.txt";
    a.outputs = {"guid-a"};
    a.dependencies = {"guid-b"};

    SourceDependencies b;
    b.source = "Assets/B.txt";
    b.outputs = {"guid-b"};
    b.dependencies = {"guid-a"};

    SourceDependencies c;
    c.source = "Assets/C.txt";
    c.outputs = {"guid-c"};
    c.dependencies = {"guid-a"};

    SourceDependencies d;
    d.source = "Assets/D.txt";
    d.outputs = {"guid-d"};
    d.dependencies = {"guid-d"};

    const DependencyGraph graph = hbn::asset_import::buildDependencyGraph({a, b, c, d});
    REQUIRE(graph.ok());
    REQUIRE(graph.cycles.size() == 2);
    REQUIRE(graph.cycles[0].size() == 2);
    CHECK(graph.cycles[0][0] == "Assets/A.txt");
    CHECK(graph.cycles[0][1] == "Assets/B.txt");
    REQUIRE(graph.cycles[1].size() == 1);
    CHECK(graph.cycles[1][0] == "Assets/D.txt");
    CHECK(graph.hasCycles());

    const std::vector<std::string> transitive_a =
        hbn::asset_import::transitiveDependencies(graph, "Assets/A.txt");
    REQUIRE(transitive_a.size() == 1);
    CHECK(transitive_a[0] == "Assets/B.txt");
    CHECK(hbn::asset_import::transitiveDependencies(graph, "Assets/D.txt").empty());

    const std::vector<std::string> affected_a =
        hbn::asset_import::affectedSources(graph, "Assets/A.txt");
    REQUIRE(affected_a.size() == 2);
    CHECK(affected_a[0] == "Assets/B.txt");
    CHECK(affected_a[1] == "Assets/C.txt");

    const std::vector<std::string> affected_b =
        hbn::asset_import::affectedSources(graph, "Assets/B.txt");
    REQUIRE(affected_b.size() == 2);
    CHECK(affected_b[0] == "Assets/A.txt");
    CHECK(affected_b[1] == "Assets/C.txt");
}

TEST_CASE("dependency graph reports missing dependency GUIDs") {
    SourceDependencies a;
    a.source = "Assets/A.txt";
    a.outputs = {"guid-a"};
    a.dependencies = {"missing-guid"};

    SourceDependencies b;
    b.source = "Assets/B.txt";
    b.outputs = {"guid-b"};
    b.dependencies = {"guid-a"};

    const DependencyGraph graph = hbn::asset_import::buildDependencyGraph({a, b});
    REQUIRE(graph.ok());
    REQUIRE(graph.unresolved.size() == 1);
    CHECK(graph.unresolved[0].source == "Assets/A.txt");
    CHECK(graph.unresolved[0].guid == "missing-guid");
    CHECK(graph.dependencies.at("Assets/A.txt").empty());
    CHECK(hbn::asset_import::directDependencies(graph, "Assets/A.txt").empty());

    const std::vector<std::string> affected_a =
        hbn::asset_import::affectedSources(graph, "Assets/A.txt");
    REQUIRE(affected_a.size() == 1);
    CHECK(affected_a[0] == "Assets/B.txt");
}

TEST_CASE("dependency graph loads Parcel import DB") {
    if (!hbn::asset_import::capabilities().dependencyGraph) {
        return;
    }

    TempDirectory temp;
    WriteText(temp.path() / "Assets" / "a.txt", "a");
    WriteText(temp.path() / "Assets" / "b.txt", "b");

    ImportOptions options;
    options.projectRoot = temp.path().string();
    options.sourceRoot = "Assets";
    options.outputRoot = "cooked";
    options.database = "import.db";
    options.jobs = 1;
    const ImportSummary imported = hbn::asset_import::runImport(options);
    REQUIRE(imported.ok());

    const DependencyGraph graph =
        hbn::asset_import::loadDependencyGraph((temp.path() / "import.db").string());
    REQUIRE(graph.ok());
    REQUIRE(graph.sources.size() == 2);
    CHECK(Contains(graph.sources, "Assets/a.txt"));
    CHECK(Contains(graph.sources, "Assets/b.txt"));
    CHECK(graph.dependencies.at("Assets/a.txt").empty());
    CHECK(graph.dependencies.at("Assets/b.txt").empty());
    CHECK(graph.unresolved.empty());
    CHECK(graph.cycles.empty());
}

TEST_CASE("dependency graph validates the database path") {
    const DependencyGraph graph = hbn::asset_import::loadDependencyGraph({});
    CHECK_FALSE(graph.ok());
    CHECK_FALSE(graph.error.empty());
}
