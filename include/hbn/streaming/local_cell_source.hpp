#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <hbn/streaming/streaming_service.hpp>

namespace hbn::streaming {

// ICellSceneSource for unpackaged .hbns cell files. request() reads the file
// synchronously; poll() decodes it. Intended for editor PIE and local preview
// worlds; packaged cells should use AssetCellSceneSource.
class LocalCellSceneSource final : public ICellSceneSource {
  public:
    explicit LocalCellSceneSource(std::string root);
    ~LocalCellSceneSource() override;

    LocalCellSceneSource(const LocalCellSceneSource&) = delete;
    LocalCellSceneSource& operator=(const LocalCellSceneSource&) = delete;

    bool request(const CellDesc& cell, std::string* error) override;
    CellSourceState poll(const CellDesc& cell, scene::SceneData& out,
                         std::string* error) override;
    void release(const CellDesc& cell) noexcept override;
    std::size_t loadedBytes(const CellDesc& cell) const noexcept override;

  private:
    struct Pending {
        std::vector<std::byte> sceneBytes;
        std::vector<std::byte> metadataBytes;
    };

    std::string root_;
    std::unordered_map<std::uint16_t, Pending> pending_;
};

} // namespace hbn::streaming
