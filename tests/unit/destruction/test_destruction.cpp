#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/destruction/destruction.hpp>
#include <hbn/scene/components.hpp>

#include <string>
#include <vector>

namespace {

class MockFractureProvider final : public hbn::destruction::FractureProvider {
  public:
    bool fracture(const hbn::destruction::FractureRequest& request,
                  std::vector<hbn::destruction::FractureChunkDesc>& chunks,
                  std::string* error) override {
        lastRequest = request;
        if (fail) {
            if (error != nullptr) {
                *error = "mock fracture failure";
            }
            return false;
        }
        chunks.resize(2);
        for (std::size_t index = 0; index < chunks.size(); ++index) {
            hbn::destruction::FractureChunkDesc& chunk = chunks[index];
            chunk.positions = {
                hbn::Vec3{0.0F, 0.0F, 0.0F},
                hbn::Vec3{1.0F, 0.0F, 0.0F},
                hbn::Vec3{0.0F, 1.0F, 0.0F},
                hbn::Vec3{0.0F, 0.0F, 1.0F},
            };
            chunk.normals.assign(4, hbn::Vec3{0.0F, 0.0F, 1.0F});
            chunk.indices = {0, 1, 2, 0, 2, 3};
            chunk.convexHull = chunk.positions;
            chunk.mass = 1.0F + static_cast<float>(index);
        }
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    hbn::destruction::FractureRequest lastRequest;
    bool fail = false;
};

} // namespace

TEST_CASE("destruction module exposes the DES-010 contract") {
    static_assert(hbn::destruction::kApiVersion == 1u);

    const hbn::destruction::ModuleInfo info = hbn::destruction::moduleInfo();
    CHECK(info.apiVersion == hbn::destruction::kApiVersion);

    const hbn::destruction::Capabilities caps = hbn::destruction::capabilities();
    CHECK(caps.fractureProvider);
    CHECK(caps.characterRagdoll);
    CHECK_FALSE(caps.runtimeVoronoi);
}

TEST_CASE("destructible components expose authoring and runtime defaults") {
    const hbn::Destructible destructible;
    CHECK(destructible.kind == hbn::DestructionKind::Fracture);
    CHECK_FALSE(destructible.fracture.valid());
    CHECK(destructible.health == doctest::Approx(100.0F));
    CHECK(destructible.impactThreshold == doctest::Approx(10.0F));
    CHECK(destructible.debrisLifetime == doctest::Approx(5.0F));
    CHECK(destructible.maxChunks == 32U);
    CHECK(destructible.detachableParts.empty());
    CHECK(destructible.enabled);

    const hbn::DestructibleState state;
    CHECK(state.health == doctest::Approx(100.0F));
    CHECK_FALSE(state.destroyed);
    CHECK(state.chunkCount == 0U);
    CHECK(state.revision == 0U);
}

TEST_CASE("fracture provider returns POD chunks and propagates failure") {
    MockFractureProvider provider;
    hbn::destruction::FractureRequest request;
    request.impactPoint = hbn::Vec3{0.1F, 0.2F, 0.3F};
    request.energy = 42.0F;
    request.seed = 7U;

    std::vector<hbn::destruction::FractureChunkDesc> chunks;
    std::string error;
    REQUIRE(provider.fracture(request, chunks, &error));
    REQUIRE(chunks.size() == 2);
    CHECK(provider.lastRequest.seed == 7U);
    CHECK(chunks[0].positions.size() == 4);
    CHECK(chunks[0].indices.size() == 6);
    CHECK(chunks[0].convexHull.size() == 4);
    CHECK(chunks[1].mass == doctest::Approx(2.0F));
    CHECK(error.empty());

    provider.fail = true;
    chunks.clear();
    CHECK_FALSE(provider.fracture(request, chunks, &error));
    CHECK(error == "mock fracture failure");
}
