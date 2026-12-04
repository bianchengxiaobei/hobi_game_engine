# Timeline fixtures

- `minimal.timeline.json`：TL-000 schema 示例，覆盖 animation/audio/activation/control/signal
  与 `HBN.CameraTrack`/`HBN.VideoTrack` 自定义轨、marker、`editor` 块和未知字段。
- `invalid/missing-clip-reference.timeline.json`：track 引用不存在的 clip index，
  用于编辑器保存前校验失败路径（失败不得覆盖原文件）。
