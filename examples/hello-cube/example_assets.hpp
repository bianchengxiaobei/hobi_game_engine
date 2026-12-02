#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <render/scene/render_scene.h>

namespace hello_cube {

struct ExampleAssetScene {
    hbg::render::RenderScene scene;
    std::uint32_t cubeMeshIndex = 0;
    std::uint32_t groundMeshIndex = 1;
    std::vector<std::byte> audioWav;
    std::string hudRml;
    std::size_t mediaAssetCount = 0;
};

bool loadExampleAssets(const std::string& root, const std::string& package, ExampleAssetScene& out,
                       std::string& error);

} // namespace hello_cube
