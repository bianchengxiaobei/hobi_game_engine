# AI scripts

最小 C# 示例：`AiAgentScript` 写黑板、用 `Nav` 停止移动，并通过
`ScriptAction script="CanSeeTarget"` 响应自定义行为树节点。

`PerceptionExample` 是应用层感知示例：用 `Physics.Raycast` 做视线遮挡，
把 `canSeeTarget`/`targetDistance` 写入黑板；引擎不新增 Perception 组件。

完整说明见 `docs/35-ai-scripting.md`。

```powershell
dotnet build examples\ai-scripts\AiAgentScript.csproj -c Release
```
