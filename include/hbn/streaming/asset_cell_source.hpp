#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

#include <hbn/asset/asset.hpp>
#include <hbn/streaming/streaming_service.hpp>

namespace hbn::streaming {

// AssetService-backed cell source. The AssetService must outlive this source.
// The owner is responsible for calling AssetService::update() each frame.
class AssetCellSceneSource final : public ICellSceneSource {
  public:
    explicit AssetCellSceneSource(asset::AssetService& assets) noexcept;
    ~AssetCellSceneSource() override;

    AssetCellSceneSource(const AssetCellSceneSource&) = delete;
    AssetCellSceneSource& operator=(const AssetCellSceneSource&) = delete;

    bool request(const CellDesc& cell, std::string* error) override;
    CellSourceState poll(const CellDesc& cell, scene::SceneData& out,
                         std::string* error) override;
    void release(const CellDesc& cell) noexcept override;
    std::size_t loadedBytes(const CellDesc& cell) const noexcept override;

    void releaseAll() noexcept;

  private:
    struct Pending {
        asset::AssetHandle scene;
        asset::AssetHandle metadata;
        std::size_t payloadBytes = 0;
        bool hasMetadata = false;
    };

    asset::AssetService& assets_;
    std::unordered_map<std::uint16_t, Pending> pending_;
};

} // namespace hbn::streaming
