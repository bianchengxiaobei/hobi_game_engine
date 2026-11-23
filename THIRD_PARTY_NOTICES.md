# Third-Party Notices

hobi_new is distributed under the MIT License (see `LICENSE`). This file lists
third-party components referenced by the engine and its modules. The list is an
initial inventory; each entry must be re-checked against the pinned revision and
its upstream license before a public release.

| Component | Version / pin | License | Usage |
|---|---|---|---|
| EnTT | 3.13 | MIT | ECS registry |
| bgfx / bx / bimg | fork pinned in `deps.lock.json` | BSD-2-Clause | Rendering backend |
| GLFW | 3.4 | zlib | Window/input host |
| Dear ImGui | v1.92.8-docking (`third_party/imgui`) | MIT | Debug UI |
| glm | vcpkg | MIT | Math |
| FlatBuffers | vcpkg | Apache-2.0 | Serialized data |
| RmlUi | vcpkg | MIT | UI documents |
| OpenAL Soft | vcpkg | LGPL-2.1-or-later | Audio runtime (dynamic library) |
| sol2 | vcpkg | MIT | Lua binding (post-beta) |
| spdlog | vcpkg | MIT | Logging |
| TLSF | local snapshot | BSD-3-Clause | Allocator |
| doctest | vcpkg | MIT | Tests |
| Catch2 | vcpkg | BSL-1.0 | Tests |
| meshoptimizer | 0.18 | MIT | Geometry compression |
| cgltf | 1.15 | MIT | glTF parsing |
| assimp | vcpkg | BSD-3-Clause | FBX import |
| zstd | 1.5.7 | BSD-3-Clause | Bundle compression |
| lz4 | 1.9.x | BSD-2-Clause | Bundle compression |
| stb_image / stb_image_resize | vendored | MIT or public domain | Image decode |
| bc7enc | vendored | MIT | BC7 encode |
| miniaudio / FFmpeg / VP9 / Opus | 后置 | 待核对 | 视频/音频解码 |

## Distribution notes

- OpenAL Soft is linked dynamically; ship its license and allow replacement of
  the DLL as required by the LGPL.
- Vendored sources retain their upstream license files under their directories.
- Do not add a dependency without updating this file and `deps.lock.json`.
