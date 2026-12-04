#include <doctest/doctest.h>

#include <hbn/destruction/fracture_asset.hpp>

#include <string>

namespace {

std::string validAssetJson() {
    return R"({
        "version": 1,
        "sourceMesh": "00112233445566778899aabbccddeeff",
        "sourceHash": "mesh-hash",
        "intactMesh": "ffeeddccbbaa99887766554433221100",
        "health": 50,
        "impactThreshold": 2,
        "debrisLifetime": 3,
        "maxChunks": 4,
        "chunks": [
            {
                "mesh": "ffeeddccbbaa99887766554433221100",
                "material": "00112233445566778899aabbccddeeff",
                "mass": 2,
                "localTransform": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1],
                "convexHull": [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1]
            },
            {
                "positions": [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1],
                "normals": [0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1],
                "uvs": [0, 0, 1, 0, 0, 1, 1, 1],
                "indices": [0, 1, 2, 0, 2, 3],
                "convexHull": [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1],
                "mass": 1
            }
        ]
    })";
}

} // namespace

TEST_CASE("fracture asset parses chunks, transforms, and CPU geometry") {
    if (!hbn::destruction::fractureAssetParsingAvailable()) {
        return;
    }
    hbn::destruction::FractureAsset asset;
    std::string error;
    REQUIRE(hbn::destruction::parseFractureAsset(validAssetJson(), asset, &error));
    CHECK(error.empty());
    CHECK(asset.valid());
    CHECK(asset.version == 1U);
    CHECK(asset.sourceMesh.valid());
    CHECK(asset.intactMesh.valid());
    CHECK(asset.sourceHash == "mesh-hash");
    CHECK(hbn::destruction::fractureSourceHashMatches(asset, "mesh-hash"));
    CHECK_FALSE(hbn::destruction::fractureSourceHashMatches(asset, "different-hash"));
    CHECK(asset.contentHash == hbn::destruction::hashFractureBytes(validAssetJson()));
    CHECK(asset.health == doctest::Approx(50.0F));
    CHECK(asset.impactThreshold == doctest::Approx(2.0F));
    CHECK(asset.debrisLifetime == doctest::Approx(3.0F));
    CHECK(asset.maxChunks == 4U);
    CHECK(asset.contentHash != 0U);
    CHECK(asset.topologyHash != 0U);
    REQUIRE(asset.chunks.size() == 2);
    CHECK(asset.chunks[0].meshAsset.valid());
    CHECK(asset.chunks[0].material.valid());
    CHECK(asset.chunks[0].mass == doctest::Approx(2.0F));
    CHECK(asset.chunks[0].localTransform.values[0] == doctest::Approx(1.0F));
    CHECK(asset.chunks[0].convexHull.size() == 4);
    CHECK(asset.chunks[1].positions.size() == 4);
    CHECK(asset.chunks[1].normals.size() == 4);
    CHECK(asset.chunks[1].uvs.size() == 4);
    CHECK(asset.chunks[1].indices.size() == 6);
}

TEST_CASE("fracture asset rejects malformed and oversized payloads") {
    if (!hbn::destruction::fractureAssetParsingAvailable()) {
        return;
    }
    hbn::destruction::FractureAsset asset;
    std::string error;
    CHECK_FALSE(hbn::destruction::parseFractureAsset("{", asset, &error));
    CHECK_FALSE(error.empty());

    std::string json = validAssetJson();
    const std::size_t versionPosition = json.find("\"version\": 1");
    REQUIRE(versionPosition != std::string::npos);
    json.replace(versionPosition, 12, "\"version\": 2");
    CHECK_FALSE(hbn::destruction::parseFractureAsset(json, asset, &error));

    CHECK_FALSE(hbn::destruction::parseFractureAsset(
        R"({"version":1,"sourceMesh":"00112233445566778899aabbccddeeff","chunks":[{"mesh":"ffeeddccbbaa99887766554433221100"}]})",
        asset, &error));
    CHECK_FALSE(error.empty());

    CHECK_FALSE(hbn::destruction::parseFractureAsset(
        R"({"version":1,"sourceMesh":"00112233445566778899aabbccddeeff","sourceHash":"h","maxChunks":65,"chunks":[{"mesh":"ffeeddccbbaa99887766554433221100"}]})",
        asset, &error));
    CHECK_FALSE(error.empty());

    CHECK_FALSE(hbn::destruction::parseFractureAsset(
        R"({"version":1,"sourceMesh":"00112233445566778899aabbccddeeff","sourceHash":"h","chunks":[]})",
        asset, &error));
    CHECK_FALSE(error.empty());

    CHECK_FALSE(hbn::destruction::parseFractureAsset(
        R"({"version":1,"sourceMesh":"00112233445566778899aabbccddeeff","sourceHash":"h","chunks":[{"mass":1}]})",
        asset, &error));
    CHECK_FALSE(error.empty());

    CHECK_FALSE(hbn::destruction::parseFractureAsset(
        R"({"version":1,"sourceMesh":"00112233445566778899aabbccddeeff","sourceHash":"h","chunks":[{"positions":[0,0,0,1,0,0,0,1,0],"indices":[0,1,3]}]})",
        asset, &error));
    CHECK_FALSE(error.empty());

    CHECK_FALSE(hbn::destruction::parseFractureAsset(
        R"({"version":1,"sourceMesh":"00112233445566778899aabbccddeeff","sourceHash":"h","chunks":[{"positions":[0,0,0,1,0,0,0,1,0],"normals":[0,0,1],"indices":[0,1,2]}]})",
        asset, &error));
    CHECK_FALSE(error.empty());

    CHECK_FALSE(hbn::destruction::parseFractureAsset(
        R"({"version":1,"sourceMesh":"00112233445566778899aabbccddeeff","sourceHash":"h","chunks":[{"positions":[0,0,0,1,0,0,0,1,0],"indices":[0,1,2],"convexHull":[0,0,0,1,0,0,2,0,0,3,0,0]}]})",
        asset, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("fracture asset cache reuses stored assets") {
    hbn::destruction::FractureAsset asset;
    asset.version = 1;
    asset.sourceMesh.bytes[0] = 1;
    asset.sourceHash = "hash";
    asset.maxChunks = 1;
    hbn::destruction::FractureChunkDesc chunk;
    chunk.meshAsset.bytes[0] = 2;
    asset.chunks.push_back(chunk);
    REQUIRE(asset.valid());

    hbn::destruction::FractureAssetCache cache;
    const auto stored = cache.store("cover", asset);
    REQUIRE(static_cast<bool>(stored));
    CHECK(cache.size() == 1);
    CHECK(cache.find("cover").get() == stored.get());
    CHECK(cache.find("missing").get() == nullptr);
    CHECK(cache.stats().entries == 1);

    cache.clear();
    CHECK(cache.size() == 0);
    CHECK(cache.find("cover").get() == nullptr);
}

TEST_CASE("prebaked fracture provider fails safely without an asset service") {
    hbn::asset::AssetService assets;
    hbn::destruction::PrebakedFractureProvider provider(assets);
    hbn::destruction::FractureRequest request;
    request.mesh.bytes[0] = 1;
    std::vector<hbn::destruction::FractureChunkDesc> chunks;
    std::string error;
    CHECK_FALSE(provider.fracture(request, chunks, &error));
    CHECK(chunks.empty());
    CHECK(error.find("unavailable") != std::string::npos);
}
