# csharp-slice

C# 垂直切片示例，验证实体/Transform、输入、RmlUi HUD、场景重载、动画和本地化 API。

## 构建脚本

```powershell
dotnet build examples/csharp-slice/scripts/Game.Scripts.csproj -c Release
```

## 运行

```powershell
hobi_cli run --project examples/csharp-slice --headless --frames=3   --script-assembly=examples/csharp-slice/build/scripts/Game.Scripts.dll   --report-json=examples/csharp-slice/build/run.json
```

窗口模式去掉 `--headless`；`R` 重载场景，`WASD/Move` 移动，`Jump` 跳跃。

## 打包

```powershell
.\examples\csharp-slice\package.ps1 -BuildDir build\win-release
```

`DEMO-006` 的自动验证入口是 `verify.ps1`：脚本构建、headless 运行、截图和 report 检查。
