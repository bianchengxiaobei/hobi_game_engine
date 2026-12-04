#include <doctest/doctest.h>

#include <hbn/asset/asset.hpp>
#include <hbn/secondary/cloth_asset.hpp>

#include <string>

namespace {

constexpr const char* kValidCloth = R"({
  "version": 1,
  "sourceMesh": "0123456789abcdef0123456789abcdef",
  "sourceHash": "sha256:cloth-source",
  "pinnedVertices": [2, 0, 2, 1],
  "skin": [
    {"bone": "Hips", "vertex": 1, "weight": 0.5},
    {"bone": "Spine", "vertex": 1, "weight": 0.5},
    {"bone": "Hips", "vertex": 2, "weight": 0.25},
    {"bone": "Spine", "vertex": 2, "weight": 0.25},
    {"bone": "Head", "vertex": 2, "weight": 0.25},
    {"bone": "Tail", "vertex": 2, "weight": 0.25}
  ],
  "jolt": {
    "pressure": 0.5,
    "friction": 0.3,
    "restitution": 0.1,
    "iterations": 7,
    "vertexRadius": 0.02,
    "gravityFactor": 0.75,
    "doubleSided": false
  },
  "collision": {"layer": 3, "mask": 123},
  "selfCollision": true
})";

bool parseFails(const char* text) {
    hbn::secondary::ClothAsset asset;
    std::string error;
    const bool result = hbn::secondary::parseClothAsset(text, asset, &error);
    CHECK_FALSE(result);
    CHECK_FALSE(error.empty());
    return !result;
}

} // namespace

TEST_CASE("cloth asset parser reads a valid sidecar") {
    if (!hbn::secondary::clothAssetParsingAvailable()) {
        MESSAGE("Parcel JSON is unavailable; skipping sidecar parser checks");
        return;
    }

    hbn::secondary::ClothAsset asset;
    std::string error;
    REQUIRE(hbn::secondary::parseClothAsset(kValidCloth, asset, &error));
    CHECK(error.empty());
    CHECK(asset.valid());
    CHECK(asset.version == 1);
    CHECK(asset.sourceMesh.valid());
    CHECK(asset.sourceMesh.toHex() == "0123456789abcdef0123456789abcdef");
    CHECK(asset.sourceHash == "sha256:cloth-source");
    CHECK(asset.topologyHash == hbn::secondary::hashClothBytes(asset.sourceHash));
    CHECK(asset.contentHash == hbn::secondary::hashClothBytes(kValidCloth));
    REQUIRE(asset.pinnedVertices.size() == 3);
    CHECK(asset.pinnedVertices[0] == 2);
    CHECK(asset.pinnedVertices[1] == 0);
    CHECK(asset.pinnedVertices[2] == 1);

    REQUIRE(asset.skin.size() == 6);
    CHECK(asset.skin[0].bone == "Hips");
    CHECK(asset.skin[0].weight == doctest::Approx(0.5F));
    CHECK(asset.skin[1].bone == "Spine");
    CHECK(asset.skin[1].weight == doctest::Approx(0.5F));
    CHECK(asset.skin[2].vertex == 2);
    CHECK(asset.skin[2].weight == doctest::Approx(0.25F));

    CHECK(asset.pressure == doctest::Approx(0.5F));
    CHECK(asset.friction == doctest::Approx(0.3F));
    CHECK(asset.restitution == doctest::Approx(0.1F));
    CHECK(asset.iterations == 7);
    CHECK(asset.vertexRadius == doctest::Approx(0.02F));
    CHECK(asset.gravityFactor == doctest::Approx(0.75F));
    CHECK_FALSE(asset.doubleSided);
    CHECK(asset.layer == 3);
    CHECK(asset.mask == 123);
    CHECK(asset.selfCollision);
}

TEST_CASE("cloth asset parser rejects malformed sidecars") {
    if (!hbn::secondary::clothAssetParsingAvailable()) {
        MESSAGE("Parcel JSON is unavailable; skipping sidecar parser checks");
        return;
    }

    CHECK(parseFails("{"));
    CHECK(parseFails(
        R"({"version": 2, "sourceMesh": "0123456789abcdef0123456789abcdef", "sourceHash": "x"})"));
    CHECK(parseFails(R"({"version": 1, "sourceMesh": "not-a-guid", "sourceHash": "x"})"));
    CHECK(parseFails(R"({"version": 1, "sourceMesh": "0123456789abcdef0123456789abcdef"})"));
    CHECK(parseFails(
        R"({"version": 1, "sourceMesh": "0123456789abcdef0123456789abcdef", "sourceHash": "x", "pinnedVertices": [-1]})"));
    CHECK(parseFails(
        R"({"version": 1, "sourceMesh": "0123456789abcdef0123456789abcdef", "sourceHash": "x", "pinnedVertices": {}})"));
    CHECK(parseFails(
        R"({"version": 1, "sourceMesh": "0123456789abcdef0123456789abcdef", "sourceHash": "x", "skin": [{"bone": "Hips", "vertex": 0, "weight": 0.2}, {"bone": "Spine", "vertex": 0, "weight": 0.2}, {"bone": "Head", "vertex": 0, "weight": 0.2}, {"bone": "Tail", "vertex": 0, "weight": 0.2}, {"bone": "Arm", "vertex": 0, "weight": 0.2}]})"));
    CHECK(parseFails(
        R"({"version": 1, "sourceMesh": "0123456789abcdef0123456789abcdef", "sourceHash": "x", "jolt": {"iterations": 0}})"));
    CHECK(parseFails(
        R"({"version": 1, "sourceMesh": "0123456789abcdef0123456789abcdef", "sourceHash": "x", "collision": {"mask": -1}})"));
}

TEST_CASE("cloth asset parser reports a missing asset") {
    hbn::asset::AssetService assets;
    hbn::secondary::ClothAsset asset;
    std::string error;
    CHECK_FALSE(hbn::secondary::loadClothAsset(assets, "missing.hbncloth", asset, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("cloth asset hash is stable and distinct") {
    CHECK(hbn::secondary::hashClothBytes("cloth") == hbn::secondary::hashClothBytes("cloth"));
    CHECK(hbn::secondary::hashClothBytes("cloth") != hbn::secondary::hashClothBytes("cloth "));
}
