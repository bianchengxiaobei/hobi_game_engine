# 20 快速开始

面向第一次运行仓库的使用者。目标是在 Windows 上完成构建、测试、运行示例、
启动编辑器和打包。

## 1. 前置条件

- Windows 10/11 x64、Visual Studio 2022（C++ 工作负载）、CMake >= 3.25。
- 设置 `VCPKG_ROOT`：
  ```powershell
  $env:VCPKG_ROOT = "E:/Dev/vcpkg"
  ```
- 可选：.NET 8 运行时与 SDK，用于 C# 脚本示例。
- 可选：Windows 字体 `C:/Windows/Fonts/segoeui.ttf` 或 `arial.ttf`，用于编辑器/HUD。

## 2. 构建与测试

```powershell
cmake --preset win-debug
cmake --build --preset win-debug
ctest --preset win-debug
```

Release：

```powershell
cmake --preset win-release
cmake --build --preset win-release
ctest --preset win-release
```

日常迭代只需要跑相关组：

```powershell
.\tools\run-tests.ps1 -Mode quick
.\tools\run-tests.ps1 -Mode editor
.\tools\run-tests.ps1 -Mode full
```

## 3. 运行 hello-cube 示例

完整模块构建（例如本工作区的 `build/render-smoke`）会构建示例和 Parcel 资产包：

```powershell
.\build\render-smoke\examples\hello-cube\Release\hbn_example_hello_cube.exe --frames=3
.\build\render-smoke\examples\hello-cube\Release\hbn_example_hello_cube.exe --headless --frames=3
```

窗口模式默认加载 `hello_cube` Mesh/Material、managed `SpinScript`、Parcel WAV
和 RmlUi HUD。详细说明见 `examples/hello-cube/README.md`。

## 4. 启动编辑器

全量构建后：

```powershell
.\build\render-smoke\editor\Release\hobi_editor.exe `
  --assets-root=<package-root> `
  --package=<package-name>
```

常用参数：

- `--scene-file=<path>`：启动时加载 `.hbnscene`。
- `--script-assembly=`、`--script-runtime-config=`、`--script-bootstrap=`：
  加载 managed 脚本程序集。
- `--plugin=<path>`（可重复）、`--plugin-manifest=<path>`、`--no-plugins`：
  启动加载动态插件；插件在帧边界热重载/PIE detach。
- `--packager=`、`--game-exe=`、`--package-output=`：配置 Package 面板。
- `--frames=N`、`--width=`、`--height=`：有界启动，用于冒烟。

编辑器操作见 `docs/22-editor-manual.md`。

## 5. 打包

游戏包：

```powershell
.\tools\release.ps1 -BuildDir build\win-release -Version 0.9.0
```

示例自包含包：

```powershell
.\examples\hello-cube\package.ps1 -BuildDir build\render-smoke -Version 0.9.0
```

产物、符号、SHA-256 与干净机器流程见 `docs/19-release-rehearsal.md`。

## 6. 常见问题

- **设备不可用（退出码 77）**：无可用 D3D11/Vulkan 设备；CI 将其视为跳过。
- **示例加载了内建网格**：`hello_cube` 资产包不存在或加载失败；检查
  `--assets-root`/`--package`，或显式使用 `--no-assets`。
- **脚本未加载**：检查 `dotnet/nethost`、脚本 DLL、runtimeconfig 与 bootstrap；
  `--no-script` 可回退到内建旋转。
- **UI 未显示**：检查 RmlUi 是否构建、字体路径是否存在；`--no-ui` 可关闭。

更完整的构建/依赖说明见 `docs/11-platform-build-deps.md`。

## C# P4.2/P5 quick check

- `Animator.SetStateMachineState/SetBlendTreeX/SetMorphWeight/SetIKTarget` 可直接操作已有组件。
- `Audio.Play` 的 voice 重载、`Assets.Preload/TryGetGuid`、`L10n.SetLocale`、`Scene.Save` 由 session/editor PIE 绑定。
- 示例：`examples/csharp-slice`，验证入口 `examples/csharp-slice/verify.ps1`。
