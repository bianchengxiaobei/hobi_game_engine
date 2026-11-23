# Third-Party Notices

hobi_new is distributed under the MIT License (see `LICENSE`). This file lists
third-party components referenced by the engine and its modules. The list is an
initial inventory; each entry must be re-checked against the pinned revision and
its upstream license before a public release.

| Component | Version / pin | License | Usage |
|---|---|---|---|
| EnTT | 3.16.0 (vcpkg) | MIT | ECS registry |
| bgfx / bx / bimg | fork pinned in `deps.lock.json` | BSD-2-Clause | Rendering backend |
| GLFW | 3.4#1 (vcpkg override) | zlib | Window/input host |
| Dear ImGui | v1.92.8-docking (`third_party/imgui`) | MIT | Debug UI |
| glm | 1.0.3 (vcpkg) | MIT | Math |
| FlatBuffers | 25.12.19 (vcpkg) | Apache-2.0 | Serialized data |
| RmlUi | 6.3 (vcpkg) | MIT | UI documents |
| OpenAL Soft | 1.25.2 (vcpkg) | LGPL-2.0-or-later AND BSD-3-Clause AND MIT | Audio runtime (dynamic library) |
| sol2 | 3.5.0 (vcpkg) | MIT | Lua binding (post-beta) |
| spdlog | 1.17.0 (vcpkg) | MIT | Logging |
| TLSF | 2020-03-29 (vcpkg) | BSD-3-Clause | Allocator |
| doctest | 2.5.3 (vcpkg) | MIT | Tests |
| Catch2 | 3.16.0 (vcpkg) | BSL-1.0 | Tests |
| Tracy | 0.14.1 (vcpkg) | BSD-3-Clause | Profiler |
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
