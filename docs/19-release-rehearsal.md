# 19 发布演练与干净机器验证

本文件是 M11 发布硬化的执行手册。目标是让同一套命令在开发机和干净 Windows 机器上
产生可验证的包、符号与校验记录，不依赖编辑器。

## 1. 前置条件

- Windows 10/11 x64、Visual Studio 2022、CMake >= 3.25。
- 已设置 `VCPKG_ROOT`，并能完成 `docs/11-platform-build-deps.md` 的 Release 构建。
- 可选：.NET 8 运行时与 `dotnet`，仅打包 C# 示例/项目时需要。
- `HBN_USE_LOCAL_DEPS=OFF` 时默认使用 ecs-graphics 的 `renderer/shaders/build.zip`；不需要本机 shader 编译器。
- 发布构建必须开启 `HBN_MSVC_DEBUG_INFO=ON`（默认 ON），否则无法收集 PDB。
- 发布/打包前建议运行 `hobi_cli project doctor --project <dir> --json`，确认 toolchain
  的 renderer（`ecs`/`hdrp`/`stub`）、packager 与 scripting 配对配置可用；通过
  `hobi_cli` 执行发布命令时可加 `--audit-log=<path>`，保留命令、参数、结果与耗时的
  JSONL 审计记录。

## 2. 标准演练

```powershell
cmake --preset win-release
cmake --build --preset win-release --parallel
ctest --preset win-release
.\tools\release.ps1 -BuildDir build/win-release -Version 0.9.0
```

`release.ps1` 会依次执行：

1. 运行 `tools/verify-ffmpeg-license.ps1`，拒绝 GPL/nonfree 的
   `HBN_FFMPEG_ROOT`；发布必须使用 LGPL FFmpeg。
2. 构建指定配置（可用 `-SkipBuild` 跳过）。
3. 跑完整 `ctest`（可用 `-SkipTests` 跳过）。
4. 生成 `hbn_sample` 资产 fixture；指定 `-LocalizationDir` 时构建非默认语言包，
   再调用 `hbn_packager` 打包游戏与 `languages/`。
5. 在包目录运行 `run.bat --headless --frames=3 --no-audio --expect-scene` 冒烟。
6. 收集游戏与运行时 DLL 的 PDB，生成符号 zip。
7. 生成主发布 zip。
8. 若构建了 `hbn_example_hello_cube`，调用 `examples/hello-cube/package.ps1` 生成
   并冒烟 `hello-cube` 示例包（可用 `-SkipExample` 跳过）。
9. 分别解压主发布 zip 与示例 zip 到临时目录，再跑一次包内冒烟，校验实际发布物。
10. 生成 `SHA256SUMS` 和 `release-manifest.json`。

开发迭代可复用已有构建：

```powershell
.\tools\release.ps1 -BuildDir build\render-smoke -SkipBuild -SkipTests
```

真实项目的资产、脚本和输出：

```powershell
.\tools\release.ps1 `
  -BuildDir build\win-release `
  -AssetsDir path\to\package\windows\mygame\1.0.0 `
  -Package mygame `
  -Version 0.9.0 `
  -ScriptAssembly path\to\GameScripts.dll `
  -ScriptRuntimeConfig path\to\Hobi.Scripting.runtimeconfig.json `
  -ScriptBootstrap path\to\Hobi.Scripting.dll `
  -ScriptClass GameMain `
  -LocalizationDir path\to\localization `
  -DefaultLocale zh-Hans `
  -RemoteManifest https://example.invalid/languages.json
```

`-AssetsDir` 的目录布局必须与 Parcel `package/<platform>/<package>/<version>` 一致。
未指定 `-AssetsDir` 时只支持 `hbn_sample`。`-LocalizationDir` 会读取
`catalog.json`，对每个非默认 locale 调用 `hbn_lang_pack`（发布构建需
`-DHBN_BUILD_LANG_PACK=ON`）；已有语言包可用 `-LanguagesDir` 与
`-LanguagesManifest` 直接传入。`-LanguageBaseUrl` 支持 `{locale}` 占位，
`-LanguageJobs` 透传 pack 构建并发。

## 3. 产物布局

```text
build/release-artifacts/
  fixture/                        # 仅自动生成的 sample 资产
  package/                        # 可直接运行的包
    hobi_new_game.exe
    run.bat
    package.json
    languages.json
    *.dll
    assets/
    languages/
  symbols/
    hobi_new_game.pdb
    fmt.pdb
    glfw3.pdb
    OpenAL32.pdb
    ...
  hobi_new-<version>-win64.zip
  hello-cube-<version>-win64.zip   # 构建示例时生成
  hobi_new-<version>-win64-symbols.zip
  SHA256SUMS
  release-manifest.json
```

- 发布 zip（主包与示例包）只含运行时包，不含 PDB。
- 符号 zip 与发布 zip 版本号一一对应；崩溃分析时必须使用同一次构建的 PDB。
- `release-manifest.json` 记录提交、脏工作区、配置、测试/冒烟结果和每个产物的 SHA-256。

## 4. 干净机器验证

1. 把 `hobi_new-<version>-win64.zip` 复制到无开发环境、无 `VCPKG_ROOT` 的 Windows 机器。
2. 解压到短路径，例如 `C:\hobi_new_release`。
3. 运行：
   ```powershell
   .\run.bat --headless --frames=3 --no-audio --expect-scene
   ```
4. 再运行一次带窗口模式，确认窗口创建、输入和退出：
   ```powershell
   .\run.bat --window --frames=120
   ```
5. 记录 Windows 版本、GPU/驱动、失败截图与退出码；任何失败都阻断发布。

当前 sample 包只有 Mesh/Material/Texture 与可选脚本，不含完整场景；带窗口模式的
画面/玩法验证在 M11 示例工程落地后补入。按用户要求，干净机器验证与 1 小时 soak
本轮暂缓，不作为当前阻塞项。

## 5. 崩溃与符号

- `hbn::platform` 已有 minidump 崩溃处理器，测试 `hbn.platform.crash handler writes a minidump`
  覆盖写盘路径。
- `HBN_MSVC_DEBUG_INFO=ON` 让 MSVC Release 编译进入 PDB；`hobi_new_game` 额外使用
  `/DEBUG:FULL` 生成完整链接 PDB。
- `release.ps1` 从构建目录索引运行时 DLL 对应的 PDB；第三方 PDB 缺失时只跳过该项，
  游戏自身 PDB 缺失则直接失败。
- 接收崩溃时收集 `.dmp`、游戏日志、`release-manifest.json`，并用同版本符号在 WinDbg
  执行 `!analyze -v`。

## 6. Soak

发布前长稳：

```powershell
.\tools\release.ps1 `
  -BuildDir build\win-release `
  -SkipBuild -SkipTests `
  -SoakSeconds 3600
```

脚本会转调 `tools/soak.ps1`，默认 60 秒采样、5 秒 warmup、内存增长阈值 1 MB。
1 小时 soak 是 M11 验收项；按用户要求当前先跳过，发布前再执行，豁免原因记录为本轮 M11 范围裁剪。

## 7. 示例包

`examples/hello-cube` 不属于 `hbn_sample` 资产包，使用独立脚本：

```powershell
.\examples\hello-cube\package.ps1 `
  -BuildDir build\render-smoke `
  -Configuration Release `
  -Version 0.9.0
```

脚本复制示例 exe、运行时 DLL、`scripts/`、`assets/`、`run.bat` 和
`package.json`，执行一次包内 headless 冒烟，并生成
`build/hello-cube-0.9.0-win64.zip`。该包已在本机窗口模式验证
`assets=1 media=2 scripted=1 audio=1 ui=1`；其中 `media=2` 表示音频与 RmlUi 均来自 Parcel `RawFileAsset`。

## 8. 已知缺口

- 尚无代码签名、安装器（MSIX/Inno Setup）、自动更新与崩溃上传服务。
- 发布流程目前仅 Windows x64；Linux/macOS 运行时打包按 `docs/16` 后置。
- 符号收集是 best-effort，不保证所有第三方 DLL 都有 PDB。
- `release.ps1` 已把构建出的 `examples/hello-cube` 作为独立 zip 纳入发布清单；
  `hbn_sample` 仍作为通用打包 fixture，不等同于完整示例工程。
