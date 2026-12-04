# 0015 PSO cache and Vulkan pipeline cache persistence

## Change

### ecs-graphics and hdrp-bgfx

`renderer/src/gfx/pso_cache.h` / `src/gfx/pso_cache.h`

- Add `PsoCacheConfig` (`directory`, `version`, `enabled`) and `PsoCacheStats`
  (`supported`, `enabled`, `hits`, `misses`, `bytes`, `readMs`, `writeMs`,
  `warmupMs`, `lastError`).

`renderer/src/gfx/device.h` / `src/gfx/device.h`

- Add `PsoCacheConfig psoCache` to `DeviceDesc`.
- Add `psoCacheStats()`, `clearPsoCache()` and `setPsoCacheEnabled()` to `Device`.

`renderer/src/gfx/device.cpp` / `src/gfx/device.cpp`

- Pass the cache config into `BgfxCallback`.
- After `bgfx::init`, mark the cache supported only when bgfx selected Vulkan.
- Forward stats, clear and runtime enable/disable to the callback.

`renderer/src/gfx/bgfx_callback.h` / `src/gfx/bgfx_callback.cpp`

- Implement `cacheReadSize` / `cacheRead` / `cacheWrite` using bgfx's pipeline
  cache id.
- Store each entry as
  `<directory>/<renderer>/<vendor-device>/<version>/<id>.bin`.
- Wrap payloads in a fixed 40-byte header with magic, format version, pipeline
  hash, payload size and FNV-1a checksum.
- Reject truncated/invalid entries, remove them and continue as a cache miss.
- Write to a temporary file and replace atomically (`MoveFileExW` on Windows,
  `std::filesystem::rename` elsewhere).
- Disable further writes after a directory/file write failure so a read-only
  cache directory does not spam errors.
- `clearCache` removes regular files only under the current cache directory.
- Statistics are mutex-protected because bgfx may create pipelines off the main
  thread.

### hobi_new

- `RenderDeviceConfig` adds `psoWarmupEnabled` and `psoCacheVersion`.
- `RenderDevice` maps the renderer cache config and works on both backends:
  Vulkan uses disk cache; D3D11 reports `supported=false` and records startup
  `warmupMs`.
- `clearPsoCache()` and `setPsoCacheEnabled()` are now functional; the no-backend
  build keeps the safe unsupported path.
- `r.pso.cache` and `r.pso.warmup` CVars are registered. `game` seeds the cache
  directory from the platform user-data directory and applies the startup CVar;
  `game`/`editor` apply runtime cache toggles through `setPsoCacheEnabled()`.
- Add `hbn_render_pso_smoke` and `hbn.render.pso_d3d11` /
  `hbn.render.pso_vulkan` tests (cold write, warm hit, version invalidation,
  truncated entry, clear, D3D11 no-op).

## Reason

Vulkan creates graphics pipelines lazily and pays driver pipeline compilation on
the first frame. bgfx already exposes the Vulkan pipeline cache through
`CallbackI::cacheReadSize/cacheRead/cacheWrite`; persisting those entries removes
the cold-start cost without changing scene submission or shader code. D3D11 has
no pipeline-state object, so it must remain a no-op apart from diagnostics.

## Verification

- `cmake --build build/agents/rm020/base --config Debug --target hbg_gfx`
  passes for ecs-graphics; manual MSVC `/W4` compile of the same two files
  against hdrp-bgfx passes (only the pre-existing `bx` C4324 warning).
- `ctest --test-dir build/agents/rm020/base -C Debug -R "hbn\\.render\\.pso"`:
  D3D11 and Vulkan 2/2 pass.
- Vulkan smoke output after a warm run:
  `coldMisses=2 warmHits=2 warmMisses=0 versionHits=0`.
- The truncated-entry run logs one `pso cache: invalid PSO cache entry` warning,
  continues rendering and rewrites the entry.
- `hbn.render.modernization*` remains 7/7 (contract + dual-backend smoke).
- Without a renderer backend, `hbn.render.modernization.*` remains 3/3 and the
  new public APIs stay safe.

## Risks / limits

- The cache path currently uses `psoCacheVersion` for the shader-pack hash slot;
  the engine default is `"1"`. Wiring the actual shader manifest/key hash is a
  follow-up before release.
- The driver key is the bgfx vendor/device id, not a driver version string.
- Read-only directory handling is implemented as write-disable/fallback; the
  automated smoke covers truncation and version invalidation, not ACL-based
  read-only directories.
- Cache data is trusted only after header/size/checksum validation. Vulkan still
  validates the pipeline cache blob when creating the `VkPipelineCache`.
