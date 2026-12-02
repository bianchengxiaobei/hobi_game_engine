#include <hbn/physics/convex_decomposition.hpp>

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

void printUsage() {
    std::cout << "usage: hbn_convex_decomposer --input=<mesh.obj> [--output=<sidecar.hbnconvex>]\n"
                 "                            [--max-parts=16] [--max-vertices=64]"
                 " [--quality=0.75]\n";
}

bool parseU32(const std::string_view text, std::uint32_t& value) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size();
}

bool parseFloat(const std::string_view text, float& value) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size();
}

bool parseIndex(const std::string_view token, const std::size_t vertexCount, std::uint32_t& index) {
    const std::size_t slash = token.find('/');
    const std::string_view number =
        slash == std::string_view::npos ? token : token.substr(0, slash);
    std::int64_t parsed = 0;
    const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), parsed);
    if (error != std::errc{} || end != number.data() + number.size() || parsed == 0) {
        return false;
    }
    const std::int64_t resolved =
        parsed < 0 ? static_cast<std::int64_t>(vertexCount) + parsed : parsed - 1;
    if (resolved < 0 || static_cast<std::uint64_t>(resolved) >= vertexCount) {
        return false;
    }
    index = static_cast<std::uint32_t>(resolved);
    return true;
}

bool loadObj(const std::filesystem::path& path, std::vector<hbn::Vec3>& vertices,
             std::vector<std::uint32_t>& indices, std::string* error) {
    std::ifstream stream(path);
    if (!stream) {
        *error = "cannot open OBJ file";
        return false;
    }
    std::string line;
    while (std::getline(stream, line)) {
        std::istringstream lineStream(line);
        std::string tag;
        lineStream >> tag;
        if (tag == "v") {
            hbn::Vec3 vertex;
            if (!(lineStream >> vertex.x >> vertex.y >> vertex.z)) {
                *error = "OBJ vertex is malformed";
                return false;
            }
            vertices.push_back(vertex);
        } else if (tag == "f") {
            std::vector<std::uint32_t> face;
            std::string token;
            while (lineStream >> token) {
                std::uint32_t index = 0;
                if (!parseIndex(token, vertices.size(), index)) {
                    *error = "OBJ face index is malformed";
                    return false;
                }
                face.push_back(index);
            }
            if (face.size() < 3) {
                *error = "OBJ face has fewer than three vertices";
                return false;
            }
            for (std::size_t index = 1; index + 1 < face.size(); ++index) {
                indices.push_back(face[0]);
                indices.push_back(face[index]);
                indices.push_back(face[index + 1]);
            }
        }
    }
    if (vertices.size() < 4) {
        *error = "OBJ has fewer than four vertices";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path input;
    std::filesystem::path output;
    hbn::physics::ConvexDecompositionSettings settings;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument == "--help" || argument == "-h") {
            printUsage();
            return 0;
        }
        if (argument.starts_with("--input=")) {
            input = std::string(argument.substr(8));
        } else if (argument.starts_with("--output=")) {
            output = std::string(argument.substr(9));
        } else if (argument.starts_with("--max-parts=")) {
            if (!parseU32(argument.substr(12), settings.maxParts)) {
                std::fprintf(stderr, "hbn_convex_decomposer: invalid --max-parts\n");
                return 1;
            }
        } else if (argument.starts_with("--max-vertices=")) {
            if (!parseU32(argument.substr(15), settings.maxVerticesPerPart)) {
                std::fprintf(stderr, "hbn_convex_decomposer: invalid --max-vertices\n");
                return 1;
            }
        } else if (argument.starts_with("--quality=")) {
            if (!parseFloat(argument.substr(10), settings.quality)) {
                std::fprintf(stderr, "hbn_convex_decomposer: invalid --quality\n");
                return 1;
            }
        } else {
            std::fprintf(stderr, "hbn_convex_decomposer: unknown argument %s\n", argv[index]);
            printUsage();
            return 1;
        }
    }
    if (input.empty()) {
        std::fprintf(stderr, "hbn_convex_decomposer: --input is required\n");
        printUsage();
        return 1;
    }
    if (output.empty()) {
        output = input;
        output.replace_extension(".hbnconvex");
    }

    std::vector<hbn::Vec3> vertices;
    std::vector<std::uint32_t> indices;
    std::string error;
    if (!loadObj(input, vertices, indices, &error)) {
        std::fprintf(stderr, "hbn_convex_decomposer: %s\n", error.c_str());
        return 1;
    }
    const std::span<const hbn::Vec3> vertexSpan(vertices);
    const std::span<const std::uint32_t> indexSpan(indices);
    hbn::physics::ConvexDecomposition decomposition;
    if (!hbn::physics::decomposeConvexMesh(vertexSpan, indexSpan, settings, decomposition,
                                           &error)) {
        std::fprintf(stderr, "hbn_convex_decomposer: %s\n", error.c_str());
        return 1;
    }
    const std::string sidecar = hbn::physics::encodeConvexDecompositionSidecar(decomposition);
    std::error_code filesystemError;
    if (!output.parent_path().empty()) {
        std::filesystem::create_directories(output.parent_path(), filesystemError);
    }
    if (filesystemError) {
        std::fprintf(stderr, "hbn_convex_decomposer: cannot create output directory\n");
        return 1;
    }
    std::ofstream stream(output, std::ios::binary | std::ios::trunc);
    if (!stream) {
        std::fprintf(stderr, "hbn_convex_decomposer: cannot open output file\n");
        return 1;
    }
    stream.write(sidecar.data(), static_cast<std::streamsize>(sidecar.size()));
    if (!stream) {
        std::fprintf(stderr, "hbn_convex_decomposer: cannot write output file\n");
        return 1;
    }
    std::cout << "parts=" << decomposition.parts.size()
              << " sourceHash=" << decomposition.sourceHash << " output=" << output.string()
              << "\n";
    return 0;
}
