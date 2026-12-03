#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace {

constexpr std::uint32_t kWidth = 640;
constexpr std::uint32_t kHeight = 360;
constexpr int kSkip = 77;

bool readFile(const std::string& path, std::vector<std::uint8_t>& bytes) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        return false;
    }
    const std::streamoff size = file.tellg();
    if (size <= 0) {
        return false;
    }
    bytes.resize(static_cast<std::size_t>(size));
    file.seekg(0, std::ios::beg);
    return static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), size));
}

} // namespace

int main(int argc, char** argv) {
    std::string screenshot;
    bool humanoid = false;
    for (int index = 1; index < argc; ++index) {
        if (std::strncmp(argv[index], "--screenshot=", 13) == 0) {
            screenshot = argv[index] + 13;
        } else if (std::strcmp(argv[index], "--humanoid") == 0) {
            humanoid = true;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return 2;
        }
    }
    if (screenshot.empty()) {
        std::fprintf(stderr, "game screenshot check: --screenshot is required\n");
        return 2;
    }

    std::vector<std::uint8_t> bytes;
    if (!readFile(screenshot, bytes)) {
        std::fprintf(stderr, "game screenshot check: screenshot missing: %s\n",
                     screenshot.c_str());
        return kSkip;
    }

    bx::DefaultAllocator allocator;
    bx::Error parseError;
    bimg::ImageContainer* image =
        bimg::imageParse(&allocator, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                         bimg::TextureFormat::RGBA8, &parseError);
    if (image == nullptr) {
        std::fprintf(stderr, "game screenshot check: decode failed\n");
        return 1;
    }
    if (image->m_width != kWidth || image->m_height != kHeight) {
        std::fprintf(stderr, "game screenshot check: unexpected size %ux%u\n", image->m_width,
                     image->m_height);
        bimg::imageFree(image);
        return 1;
    }

    const auto* pixels = static_cast<const std::uint8_t*>(image->m_data);
    std::size_t meshPixels = 0;
    std::size_t vfxPixels = 0;
    std::size_t backgroundPixels = 0;
    std::size_t skinPixels = 0;
    const std::size_t count = static_cast<std::size_t>(image->m_width) * image->m_height;
    for (std::size_t index = 0; index < count; ++index) {
        const std::uint8_t red = pixels[index * 4 + 0];
        const std::uint8_t green = pixels[index * 4 + 1];
        const std::uint8_t blue = pixels[index * 4 + 2];
        const bool warmSkin = red > 180 && green > 60 && green < 190 && blue < 120;
        const bool coolSkin = blue > 190 && green > 120 && red < 120;
        if (warmSkin || coolSkin) {
            ++skinPixels;
        }
        if (red > 180 && red > blue + 25 && green > blue) {
            ++vfxPixels;
        } else if (red > 150 && green > 150 && blue > 150 && blue >= red && green >= red) {
            ++meshPixels;
        } else if (blue < 100 && red < 80) {
            ++backgroundPixels;
        }
    }
    bimg::imageFree(image);

    std::printf("game screenshot check: mesh=%llu vfx=%llu skin=%llu background=%llu\n",
                static_cast<unsigned long long>(meshPixels),
                static_cast<unsigned long long>(vfxPixels),
                static_cast<unsigned long long>(skinPixels),
                static_cast<unsigned long long>(backgroundPixels));
    if (humanoid) {
        if (skinPixels < 300 || backgroundPixels < 10000) {
            std::fprintf(stderr, "game screenshot check: humanoid skin pixels missing\n");
            return 1;
        }
        return 0;
    }
    if (meshPixels < 200 || vfxPixels < 200 || backgroundPixels < 10000) {
        std::fprintf(stderr, "game screenshot check: scene mesh or VFX pixels missing\n");
        return 1;
    }
    return 0;
}
