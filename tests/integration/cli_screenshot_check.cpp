#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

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

bool readText(const std::string& path, std::string& text) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    std::string line;
    while (std::getline(file, line)) {
        text += line;
        text += '\n';
    }
    return true;
}

std::optional<long long> numberField(const std::string_view json, const std::string_view key) {
    const std::string needle = "\"" + std::string(key) + "\"";
    std::size_t position = json.find(needle);
    if (position == std::string_view::npos) {
        return std::nullopt;
    }
    position += needle.size();
    while (position < json.size() && (json[position] == ' ' || json[position] == '\t' ||
                                      json[position] == '\r' || json[position] == '\n')) {
        ++position;
    }
    if (position >= json.size() || json[position] != ':') {
        return std::nullopt;
    }
    ++position;
    while (position < json.size() && (json[position] == ' ' || json[position] == '\t' ||
                                      json[position] == '\r' || json[position] == '\n')) {
        ++position;
    }
    bool negative = false;
    if (position < json.size() && json[position] == '-') {
        negative = true;
        ++position;
    }
    if (position >= json.size() || json[position] < '0' || json[position] > '9') {
        return std::nullopt;
    }
    long long value = 0;
    while (position < json.size() && json[position] >= '0' && json[position] <= '9') {
        value = value * 10 + static_cast<long long>(json[position] - '0');
        ++position;
    }
    return negative ? -value : value;
}

bool hasEmptyArrayField(const std::string_view json, const std::string_view key) {
    const std::string needle = "\"" + std::string(key) + "\"";
    std::size_t position = json.find(needle);
    if (position == std::string_view::npos) {
        return false;
    }
    position += needle.size();
    while (position < json.size() && (json[position] == ' ' || json[position] == '\t' ||
                                      json[position] == '\r' || json[position] == '\n')) {
        ++position;
    }
    if (position >= json.size() || json[position] != ':') {
        return false;
    }
    ++position;
    while (position < json.size() && (json[position] == ' ' || json[position] == '\t' ||
                                      json[position] == '\r' || json[position] == '\n')) {
        ++position;
    }
    if (position >= json.size() || json[position] != '[') {
        return false;
    }
    ++position;
    while (position < json.size() && (json[position] == ' ' || json[position] == '\t' ||
                                      json[position] == '\r' || json[position] == '\n')) {
        ++position;
    }
    return position < json.size() && json[position] == ']';
}

int colorDistance(const std::uint8_t* left, const std::uint8_t* right) {
    return std::abs(static_cast<int>(left[0]) - static_cast<int>(right[0])) +
           std::abs(static_cast<int>(left[1]) - static_cast<int>(right[1])) +
           std::abs(static_cast<int>(left[2]) - static_cast<int>(right[2]));
}

} // namespace

int main(int argc, char** argv) {
    std::string screenshot;
    std::string runJson;
    for (int index = 1; index < argc; ++index) {
        if (std::strncmp(argv[index], "--screenshot=", 13) == 0) {
            screenshot = argv[index] + 13;
        } else if (std::strncmp(argv[index], "--run-json=", 11) == 0) {
            runJson = argv[index] + 11;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return 2;
        }
    }
    if (screenshot.empty() || runJson.empty()) {
        std::fprintf(stderr, "cli screenshot check: --screenshot and --run-json are required\n");
        return 2;
    }

    std::vector<std::uint8_t> bytes;
    if (!readFile(screenshot, bytes)) {
        std::fprintf(stderr, "cli screenshot check: screenshot missing: %s\n", screenshot.c_str());
        return kSkip;
    }
    std::string report;
    if (!readText(runJson, report)) {
        std::fprintf(stderr, "cli screenshot check: run report missing: %s\n", runJson.c_str());
        return kSkip;
    }
    if (numberField(report, "active").value_or(-1) != 2) {
        std::fprintf(stderr, "cli screenshot check: scripts.active is not 2\n");
        return 1;
    }
    if (numberField(report, "objects").value_or(-1) != 1) {
        std::fprintf(stderr, "cli screenshot check: render.objects is not 1\n");
        return 1;
    }
    if (!hasEmptyArrayField(report, "errors")) {
        std::fprintf(stderr, "cli screenshot check: run report contains errors\n");
        return 1;
    }
    const std::optional<long long> expectedWidth = numberField(report, "windowWidth");
    const std::optional<long long> expectedHeight = numberField(report, "windowHeight");
    if (!expectedWidth.has_value() || !expectedHeight.has_value() || *expectedWidth <= 0 ||
        *expectedHeight <= 0) {
        std::fprintf(stderr, "cli screenshot check: run report has no window size\n");
        return 1;
    }

    bx::DefaultAllocator allocator;
    bx::Error parseError;
    bimg::ImageContainer* image =
        bimg::imageParse(&allocator, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                         bimg::TextureFormat::RGBA8, &parseError);
    if (image == nullptr) {
        std::fprintf(stderr, "cli screenshot check: decode failed\n");
        return 1;
    }
    if (image->m_width != static_cast<std::uint32_t>(*expectedWidth) ||
        image->m_height != static_cast<std::uint32_t>(*expectedHeight)) {
        std::fprintf(stderr, "cli screenshot check: unexpected size %ux%u\n", image->m_width,
                     image->m_height);
        bimg::imageFree(image);
        return 1;
    }

    const auto* pixels = static_cast<const std::uint8_t*>(image->m_data);
    const std::size_t count = static_cast<std::size_t>(image->m_width) * image->m_height;
    const std::uint8_t* background = pixels;
    const std::size_t center =
        (static_cast<std::size_t>(image->m_height / 2U) * image->m_width + image->m_width / 2U) *
        4U;
    std::size_t nonBackground = 0;
    for (std::size_t index = 0; index < count; ++index) {
        if (colorDistance(pixels + index * 4U, background) > 24) {
            ++nonBackground;
        }
    }
    const int centerDistance = colorDistance(pixels + center, background);
    bimg::imageFree(image);

    std::printf("cli screenshot check: nonBackground=%llu centerDistance=%d\n",
                static_cast<unsigned long long>(nonBackground), centerDistance);
    if (nonBackground < 1000U || centerDistance < 24) {
        std::fprintf(stderr, "cli screenshot check: scene was not rendered\n");
        return 1;
    }
    return 0;
}
