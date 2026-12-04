# Third-Party Notices

hobi_new is distributed under the MIT License (see `LICENSE`). This file lists
third-party components referenced by the engine and its modules. The list is an
initial inventory; each entry must be re-checked against the pinned revision and
its upstream license before a public release.

| Component | Version / pin | License | Usage |
|---|---|---|---|
| EnTT | 3.16.0 (vcpkg) | MIT | ECS registry |
| Box2D | 3.1.1 (vcpkg, optional) | MIT | Independent 2D physics (`HBN_ENABLE_PHYSICS2D`) |
| bgfx / bx / bimg | fork pinned in `deps.lock.json` | BSD-2-Clause | Rendering backend |
| GLFW | 3.4#1 (vcpkg override) | zlib | Window/input host |
| Dear ImGui | v1.92.8-docking (`third_party/imgui`) | MIT | Debug UI |
| glm | 1.0.3 (vcpkg) | MIT | Math |
| FlatBuffers | 25.12.19 (vcpkg) | Apache-2.0 | Serialized data |
| Recast Navigation | 1.6.0#1 (vcpkg) | Zlib | Navmesh bake/query (post-beta AI) |
| BehaviorTree.CPP | 4.10.0 (vcpkg) | MIT | Behavior trees (post-beta AI) |
| minitrace | 2023-04-23 (vcpkg) | MIT | BehaviorTree.CPP dependency |
| tinyxml2 | 11.0.0 (vcpkg) | Zlib | BehaviorTree.CPP XML parser |
| RmlUi | 6.3 (vcpkg) | MIT | UI documents |
| OpenAL Soft | 1.25.2 (vcpkg) | LGPL-2.0-or-later AND BSD-3-Clause AND MIT | Audio runtime (dynamic library) |
| sol2 | 3.5.0 (vcpkg) | MIT | Lua binding (post-beta) |
| spdlog | 1.17.0 (vcpkg) | MIT | Logging |
| TLSF | 2020-03-29 (vcpkg) | BSD-3-Clause | Allocator |
| doctest | 2.5.3 (vcpkg) | MIT | Tests |
| Catch2 | 3.16.0 (vcpkg) | BSL-1.0 | Tests |
| Tracy | 0.14.1 (vcpkg) | BSD-3-Clause | Profiler |
| RenderDoc in-application API | 1.0 ABI prefix (private declarations) | MIT | Optional GPU capture via dynamically loaded `renderdoc.dll`; no RenderDoc binary is shipped |
| meshoptimizer | 0.18 | MIT | Geometry compression |
| cgltf | 1.15 | MIT | glTF parsing |
| assimp | vcpkg | BSD-3-Clause | FBX import |
| zstd | 1.5.7 | BSD-3-Clause | Bundle compression |
| lz4 | 1.9.x | BSD-2-Clause | Bundle compression |
| stb_image / stb_image_resize | vendored | MIT or public domain | Image decode |
| bc7enc | vendored | MIT | BC7 encode |
| FFmpeg | 9.0.2#1 (vcpkg) or external `HBN_FFMPEG_ROOT`, dynamic | LGPL-2.1-or-later preferred; GPL/nonfree builds must not ship | Video demux/decode; runtime allowlist VP9/Opus/WebM |

## Distribution notes

- OpenAL Soft is linked dynamically; ship its license and allow replacement of
  the DLL as required by the LGPL.
- Box2D is linked dynamically on Windows when `HBN_ENABLE_PHYSICS2D=ON`; ship
  its MIT copyright notice with the `box2d.dll` copy.
- FFmpeg is linked dynamically; ship its license/notice, provide the
  corresponding source or written offer, and allow replacement of the DLLs.
  A local `HBN_FFMPEG_ROOT` may be a GPL/nonfree build;
  `tools/verify-ffmpeg-license.ps1` rejects `--enable-gpl`/`--enable-nonfree`
  during release. The current LGPL verification build is
  `build/ffmpeg-lgpl` (vcpkg FFmpeg 9.0.2 source). Release review must also confirm the vcpkg FFmpeg feature set,
  the H.264/AAC patent obligations, and the LGPL terms; runtime video loading
  only allows VP9/Opus/WebM.
- `tests/fixtures/video/*.webm` are FFmpeg FATE sample vectors used only by
  tests; source URLs and hashes are recorded in `tests/fixtures/video/SOURCE.md`.
- Vendored sources retain their upstream license files under their directories.
- RenderDoc is not bundled or redistributed. The engine only declares the
  public in-application API and loads a user-installed/injected
  `renderdoc.dll` when present.
- Do not add a dependency without updating this file and `deps.lock.json`.
