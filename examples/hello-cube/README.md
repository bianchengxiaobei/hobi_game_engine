# hello-cube

M11 的垂直切片：窗口、`RenderScene`、相机/灯光、managed C# 脚本、音频和
RmlUi HUD 一起运行，不启动编辑器。

## 构建

```powershell
cmake --preset win-release
cmake --build --preset win-release --target hbn_example_hello_cube
```

`HBN_BUILD_EXAMPLES=ON` 默认开启；Linux/macOS 当前跳过窗口示例。若
`dotnet/nethost` 可用，构建会同时编译 `scripts/HelloCube.Scripts.csproj` 并把
`nethost.dll` 复制到示例目录。Parcel 模块可用时还会构建
`hbn_hello_cube_asset_pack`，生成 `hello_cube` Mesh/Material、WAV 音频和 RML HUD 包。

可执行文件：

```text
build/win-release/examples/hello-cube/Release/hbn_example_hello_cube.exe
```

## 运行

窗口模式默认加载 Parcel Mesh/Material、WAV 音频和 RML HUD，运行 `SpinScript`：

```powershell
.\build\win-release\examples\hello-cube\Release\hbn_example_hello_cube.exe
```

渲染 3 帧后退出：

```powershell
.\build\win-release\examples\hello-cube\Release\hbn_example_hello_cube.exe --frames=3
```

无窗口自检（脚本 + 逻辑音频，不初始化 GPU）：

```powershell
.\build\win-release\examples\hello-cube\Release\hbn_example_hello_cube.exe --headless --frames=3
```

预期输出：

```text
hello-cube: headless frames=3 meshes=3 objects=2 assets=1 media=2 scripted=1 audio=1
```

可选开关：

- `--no-script`：关闭 managed 脚本，回退到 C++ 内建旋转。
- `--no-audio`：不初始化 OpenAL/逻辑音频。
- `--no-ui`：不加载 RmlUi HUD。
- `--no-assets`：跳过 Parcel 资产，使用 C++ 内建网格回退。
- `--assets-root=`、`--package=`：覆盖默认 `hello_cube` 资产包路径。
- `--script-assembly=`、`--script-runtime-config=`、`--script-bootstrap=`、
  `--script-class=`：覆盖 CMake 生成的默认脚本路径。

`--frames=N` 同时用于窗口/无窗口模式；设备不可用时返回 `77`，便于 CI 跳过。

## 自包含打包

```powershell
.\examples\hello-cube\package.ps1 -BuildDir build\win-release -Version 0.9.0
```

产物在 `build/hello-cube-package`，并生成 `build/hello-cube-<version>-win64.zip`；
包内包含 exe、运行时 DLL、`scripts/`、`assets/`、`run.bat` 和 `package.json`。脚本默认从包目录
执行一次 headless 冒烟；窗口模式可直接运行：

```powershell
cd build\hello-cube-package
.\run.bat --frames=120
```

## 当前内容

- `SpinScript` 通过 ECS `Script` 组件驱动立方体旋转，C# `[ScriptField] Speed`
  可在编辑器检查器中使用。
- `LocalTransform` 四元数/缩放/位置从脚本 World 直接写入渲染世界矩阵。
- Parcel `RawFileAsset` 提供 16-bit PCM WAV，经 `AudioService::loadWav`/`play`
  播放；无资产时回退到内建 beep。
- Parcel `RawFileAsset` 提供 RmlUi HUD（`assets/hello-cube.rml`），显示脚本/音频状态并
  随窗口 resize 更新；无资产时回退到内联文档。
- `hello_cube` Parcel 包提供 cube/ground Mesh、Material、WAV 与 RML；
  `AssetService`/`RenderAssetRegistry` 和 `openRaw` 在启动时加载并替换内建内容。
- `RenderScene` 中包含立方体、地面、透视相机和方向光。

## 下一阶段

- 干净机器验证与 1 小时 soak 按用户要求暂缓，发布前再执行。
