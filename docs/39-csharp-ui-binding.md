# 39 C# UI 脚本绑定

## 0. 状态与范围

- 状态：进行中（UI-001 完成），依赖 `docs/36` 的 P0/G1–G9、`docs/08` 的 RmlUi 运行时。
- 目标：让 C# 脚本能加载/查找 RML 文档、读写元素、接收点击和值变更、绑定数据，
  继续以 RML 作为 UI 作者层，不引入第二套游戏 UI 框架。
- 非目标：C# 声明式游戏 UI、运行时生成任意 RML 结构、CSS 编辑器、复杂动画/过渡 API。

## 1. 现状

`UiService` 已经具备较完整的能力（`include/hbn/ui/ui_service.hpp`）：

- `loadDocument`/`loadDocumentFromMemory`/`unloadDocument`/`setVisible`/`reloadDocuments`；
- `onClick`/`onClickDelegated`/`onValueChanged`；
- `text`/`setText`、`value`/`setValue`、`setStyle`；
- `bindData`/`setData`/`data`（当前字符串值）；
- `attachInput`/`pollInput`/`dispatchInputFrame`/`captures*`/`pointerOverUi`；
- `setLocalizedText`/`applyLocalization`/`reloadDocuments`。

UiService 已补充 `onValueChanged`/`elementExists`/`documentCount`/`documentAt`/
`findDocument`/`documentExists`/`documentVisible`/`setOnLocaleChanged`（UI-001/UI-003）；
HostApiV1 已追加 UI 文档级回调并升到 ABI v16（UI-002，`sizeof(HostApiV1)=976`）。
C# `UiDocument`/`Ui` 已提供文档句柄、读写 API 和点击/委托/值变更事件（UI-003/UI-004/UI-005）；managed 订阅表在实例销毁时自动退订。

```csharp
public static class Ui
{
    public static bool SetText(string elementId, string text);
    public static bool SetVisible(string elementId, bool visible);
}
```

（`managed/Hobi.Scripting/Ui.cs:3`）

缺口：

- 没有文档句柄；多文档/多图层无法区分；
- 没有点击、值变更事件；
- 没有元素存在性、读取文本、读取/写入表单值、设置样式（native 侧已具备）；
- 没有数据绑定；
- 没有 UI 捕获状态；
- 现有 `setUiSetTextCallback`/`setUiSetVisibleCallback` 在 game/editor/session 未接线。

## 2. C# API

### 2.1 文档句柄

```csharp
public readonly struct UiDocument
{
    public uint Handle { get; }
    public bool IsValid { get; }
    public bool IsVisible { get; }

    public bool SetVisible(bool visible);
    public bool Exists(string elementId);
    public bool SetText(string elementId, string text);
    public string GetText(string elementId);
    public bool SetValue(string elementId, string value);
    public string GetValue(string elementId);
    public bool SetStyle(string elementId, string property, string value);

    public bool OnClick(string elementId, Action callback);
    public bool OnClickDelegated(string containerId, Action<string> callback);
    public bool OnValueChanged(string elementId, Action<string> callback);
}
```

```csharp
public static class Ui
{
    public static UiDocument LoadDocument(string path, bool show = true);
    public static UiDocument LoadDocumentFromMemory(string rml, string source = "[memory]",
        bool show = true);
    public static void UnloadDocument(UiDocument document);
    public static UiDocument FindDocument(string path);
    public static int DocumentCount { get; }
    public static UiDocument GetDocument(int index);

    public static bool BindData(string name, string value);
    public static bool SetData(string name, string value);
    public static string GetData(string name);
    public static bool RebindAll();

    // 兼容旧 API：作用于最近加载且仍存活的文档
    public static bool SetText(string elementId, string text);
    public static bool SetVisible(string elementId, bool visible);

    public static bool CapturesPointer { get; }
    public static bool CapturesKeyboard { get; }
    public static bool CapturesText { get; }
    public static bool PointerOverUi { get; }
}
```

约束：

- `UiDocument` 句柄在 `UnloadDocument` 或运行时关闭后失效；无效句柄的操作返回
  false/空串，不抛异常。
- `LoadDocument` 失败返回 `UiDocument(0)`；错误进入脚本 `lastError`。
- `FindDocument(path)` 按 RML 源路径精确匹配；内存文档按 `source` 匹配。
- `GetDocument(index)` 范围外返回 `UiDocument(0)`；顺序为加载顺序。
- 旧 `Ui.SetText/SetVisible` 保留；新代码必须使用 `UiDocument`，避免多文档歧义。
- `BindData` 必须在目标文档加载前调用；`SetData` 只支持字符串，数字/颜色 P3 后续。
- `RebindAll` 用于 `reloadDocuments` 后手动恢复订阅；运行时能自动恢复时自动调用。

### 2.2 事件语义

- 事件在帧边界排队后派发，不在 RmlUi 的 `ProcessEvent` 栈内执行脚本。
- `OnClick`：元素被点击；静态元素。
- `OnClickDelegated`：容器内任意带 id 的后代被点击，回调收到最近的 id；
  用于动态列表/背包格子。
- `OnValueChanged`：`input`/`textarea`/`select` 值变化；回调收到新值。
- 回调在 `OnUpdate` 前、`OnLateUpdate` 前按订阅顺序派发；同一帧同一元素多次事件
  按产生顺序派发。
- 回调内允许调用 UI 读写和 `Entity` 操作；结构变更仍经 `CommandBuffer`。
- 回调内禁止 `UnloadDocument` 当前文档；建议入队到下一帧。
- 脚本实例销毁/热重载时自动退订；文档 `reloadDocuments` 后自动恢复订阅（见 §4）。

### 2.3 UI 输入捕获

- `CapturesPointer`/`CapturesKeyboard`/`CapturesText` 映射 `UiService::captures*`。
- `PointerOverUi` 映射 `pointerOverUi`。
- 输入服务已在 UI 捕获时清空 `Move/Jump/Fire`；原始鼠标/键盘查询仍可读，
  由脚本自行决定是否屏蔽。
- UI 文本输入不通过 `Input` 暴露；表单值通过 `GetValue` 读取。

## 3. 原生与 ABI 设计

### 3.1 新增 host 回调（建议 ABI v8 或 v9，按阶段）

```cpp
using UiLoadDocumentFn = int (*)(const std::uint8_t* path, int length, int show,
    std::uint32_t* outDocument);
using UiLoadDocumentFromMemoryFn = int (*)(const std::uint8_t* rml, int rmlLength,
    const std::uint8_t* source, int sourceLength, int show, std::uint32_t* outDocument);
using UiUnloadDocumentFn = void (*)(std::uint32_t document);
using UiFindDocumentFn = int (*)(const std::uint8_t* path, int length,
    std::uint32_t* outDocument);
using UiDocumentCountFn = int (*)();
using UiDocumentAtFn = int (*)(int index, std::uint32_t* outDocument);
using UiElementExistsFn = int (*)(std::uint32_t document, const std::uint8_t* id,
    int length);
using UiGetTextFn = int (*)(std::uint32_t document, const std::uint8_t* id, int idLength,
    std::uint8_t* buffer, int capacity);
using UiSetValueFn = int (*)(std::uint32_t document, const std::uint8_t* id, int idLength,
    const std::uint8_t* value, int valueLength);
using UiGetValueFn = int (*)(std::uint32_t document, const std::uint8_t* id, int idLength,
    std::uint8_t* buffer, int capacity);
using UiSetStyleFn = int (*)(std::uint32_t document, const std::uint8_t* id, int idLength,
    const std::uint8_t* property, int propertyLength,
    const std::uint8_t* value, int valueLength);
using UiBindDataFn = int (*)(const std::uint8_t* name, int nameLength,
    const std::uint8_t* value, int valueLength);
using UiSetDataFn = int (*)(const std::uint8_t* name, int nameLength,
    const std::uint8_t* value, int valueLength);
using UiGetDataFn = int (*)(const std::uint8_t* name, int nameLength,
    std::uint8_t* buffer, int capacity);
using UiSubscribeFn = int (*)(std::uint32_t document, const std::uint8_t* elementId,
    int elementIdLength, int kind, int subscriptionId);
using UiUnsubscribeFn = int (*)(std::uint32_t document, int subscriptionId);
using UiCaptureStateFn = int (*)(int query, int* value);
using UiDocumentValidFn = int (*)(std::uint32_t document);
using UiDocumentVisibleFn = int (*)(std::uint32_t document, int* visible);
using UiDocumentSetTextFn = int (*)(std::uint32_t document, const std::uint8_t* id,
    int idLength, const std::uint8_t* text, int textLength);
using UiDocumentSetVisibleFn = int (*)(std::uint32_t document, int visible);
```

- `kind`：0=click，1=delegated click，2=value changed。
- `subscriptionId` 由 managed Bootstrap 分配；native 只保存 id 并回调 managed。
- `UiSubscribeFn` 内部调用 `UiService::onClick/onClickDelegated/onValueChanged`；
  需要新增 `UiService::onValueChanged` 和 `setOnLocaleChanged`。
- 旧 `UiSetText/SetVisible` 保留，映射到「最近加载且存活」的文档。

### 3.2 native → managed 事件

在 `ManagedFunctions` 增加：

```cpp
using DispatchUiEventFn = void (*)(int subscriptionId, const std::uint8_t* elementId,
    int elementIdLength, const std::uint8_t* value, int valueLength);
```

- C++ `UiService` 回调只做一件事：把 `subscriptionId + elementId + value` 放进
  帧事件队列；`ScriptService` 在帧边界调用 `dispatchUiEvent`。
- 队列必须按产生顺序；事件派发期间不直接调用 `UiService` 的 RmlUi 上下文。
- 如果订阅已失效，dispatch 返回 false，native 自动移除该 listener。

### 3.3 生命周期

1. 脚本 `OnCreate` 中 `Ui.LoadDocument` 或 `FindDocument` 获取句柄。
2. `OnClick/OnValueChanged` 分配 `subscriptionId`，native 注册 listener。
3. 脚本实例 `OnDestroy`：Bootstrap 遍历该实例的订阅并调用 `UiUnsubscribeFn`。
4. 文档 `unloadDocument`：native 清理该文档所有 listener；后续 dispatch 失败。
5. `reloadDocuments`（语言切换）：native 丢弃 listener，触发 `onLocaleChanged`；
   ScriptService 调用 managed `RebindAll`，按存活订阅重新注册。
6. 热重载：旧实例销毁退订；新实例 `OnCreate` 重新订阅；文档句柄不变。

## 4. 数据绑定

- RML 文档用 `data-model="hbn"`，表达式如 `{{ title }}`。
- `Ui.BindData("title", "Hello")` 必须在 `LoadDocument` 前；否则新文档加载时
  变量不存在。
- `Ui.SetData` 更新字符串并 `DirtyVariable`；P3 只支持字符串。
- 数字/布尔/颜色值通过 `ToString` 转字符串，后续扩展 typed binding 时保留兼容。
- 数据模型是 `UiService` 级，不是文档级；同名变量影响所有 `data-model="hbn"` 文档。

## 5. 测试计划

| 测试 | 类型 | 内容 |
|---|---|---|
| `script.ui.document` | 单测 | load/fromMemory/find/count/unload、无效句柄 |
| `script.ui.text` | 单测 | setText/getText、缺失元素、旧 API |
| `script.ui.value` | 单测 | input/textarea setValue/getValue |
| `script.ui.style` | 单测 | setStyle 生效（RmlUi 属性查询） |
| `script.ui.click` | 单测 | 模拟点击静态元素，脚本收到一次回调 |
| `script.ui.delegated` | 单测 | 动态列表行点击，收到最近 id |
| `script.ui.value_changed` | 单测 | 表单 change 事件回调 |
| `script.ui.reload` | 单测 | `reloadDocuments` 后订阅自动恢复 |
| `script.ui.destroy` | 单测 | 脚本销毁后不再收到事件 |
| `script.ui.bind_data` | 单测 | 字符串绑定更新 |
| `script.ui.minecraft` | 集成 | game/session 真实 UI 接线，`Ui.SetText` 返回 true |

UI 单测使用 `UiService::loadDocumentFromMemory` + `dispatchInput`/直接调用 listener
方式模拟点击；不需要 GPU。GPU/视觉回归沿用现有 `-Mode ui` 的 `hbn.ui.*`。

## 6. 任务清单

- [x] UI-001 扩展 `UiService`：`onValueChanged`、`elementExists`、`documentCount`/
  `documentAt`、`setOnLocaleChanged`；新增 `hbn.ui.*` 覆盖文档枚举、元素存在性与
  表单 change 回调（36 断言）。
- [x] UI-002 host 回调类型 + ABI 追加；旧 `UiSetText/SetVisible` 映射默认文档。
  `HostApiV1` 当时为 v16/976 字节，尾部新增 load/find/count/at、元素存在性、文本/值/样式、
  数据绑定、订阅、捕获，以及文档有效性/可见性/文本/可见性写入回调；当前共享树为 v19/1048
  （含资产变体回调），managed 镜像同步。
- [x] UI-003 managed `UiDocument`/`Ui` 文档 API：load/fromMemory/find/count/at/unload、
  IsValid/IsVisible、元素存在性、文本/值/样式、BindData/SetData/GetData、捕获状态；
  native 文档回调经 `ScriptUiDocumentCallbacks` 接到 `UiService`。
- [x] UI-004 native → managed 事件队列：`ScriptService::update` 前派发；managed 订阅表、
  `Ui.RebindAll` 与实例销毁自动退订已接。
- [x] UI-005 点击/委托点击/值变更：`UiDocument.OnClick/OnClickDelegated/OnValueChanged`；
  session 事件用例 47 断言通过（含 reload 后 `RebindAll`）。
- [x] UI-006 字符串数据绑定与加载顺序约束：`BindData` 必须在文档加载前声明；
  文档已加载后新增变量返回 false，已有变量仍可用 `SetData` 更新。
- [x] UI-007 表单值/样式/元素存在性；`UiDocument.GetValue/SetValue/SetStyle/Exists` 已测。
- [x] UI-008 game/session/editor PIE 接线（BASE-002 扩展）；legacy 技术演示路径无 UI 服务时按 false 降级。
- [x] UI-009 单测 + 集成 + 无 UI 服务降级：UI 服务事件、session 文档/事件、无 UI fallback 均有用例。
- [x] UI-010 更新 `docs/08`、`docs/09`、`docs/21`、`docs/22`。

## 7. 验收标准

- C# 能加载/查找/卸载 RML 文档，并用句柄读写文本、值、样式。
- 点击按钮/列表行能回调到脚本；表单值变化能回调；脚本销毁后不再收到。
- `reloadDocuments`（语言切换）后事件仍工作，无需重启。
- `Ui.SetText/SetVisible` 在真实游戏运行时返回 true（有对应文档/元素时）。
- UI 捕获状态可读，UI 打开时游戏输入按现有规则被阻断。
- 多文档、无 UI 服务、无效句柄、已卸载文档都不崩溃。
- 热重载后脚本重新订阅，状态（`State`）保持。

## 8. 限制与后续

- P3 不做运行时创建/删除任意 RML 元素；动态列表仍由 RML 模板 + delegated click 处理。
- 复杂数据绑定（数字/颜色/数组）后置；P3 只字符串。
- 不暴露 `Rml::Element*` 或原生指针；所有元素用字符串 id。
- UI 回调是主线程同步；重 UI 操作应避免每帧大量 `SetStyle`。
- C# 声明式 UI 原型只属于编辑器工具，不进入游戏运行时。
