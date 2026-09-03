# facet

基于 **Open CASCADE 8.0.1 + Qt 6.8 (MSVC x64)** 的 STEP 查看器：
STEP 导入到 XCAF/OCAF 文档，AIS 三维显示交互，支持事务级撤销/重做与全应用事件同步。

## 功能

- STEP（含装配结构/名称/颜色）→ XCAF 文档（`STEPCAFControl_Reader`）
- `XCAFPrs_AISObject` 显示，装配树面板、属性面板（名称/颜色/可见性）
- 选择粒度：零件 / 面 / 边（`AIS_Shape::SelectionMode`，面/边反查所属零件）
- 所有修改 = 一个 OCAF 事务（RAII）+ 一个文档事件（增/删/改分类），撤销/重做事件方向自动反转
- 文档持久化（BinXCAF，`*.xbf`）
- 手动鼠标手势（左键旋转、中键平移、右键/滚轮缩放），不经 `AIS_ViewController`

## 架构与模块边界

```
core/   facet_core 静态库 —— 纯 C++（OCCT + STL），零 Qt 依赖
        ├─ Document       文档门面：唯一写入口 + 事务 + 事件发布
        ├─ CommandScope   RAII 事务（提交/回滚）
        ├─ IDocObserver   观察者接口（裸指针，非拥有）
        └─ DocChange      事件载荷（entry 集合 + 属性明细）

app/    facet_app —— Qt 展示层（依赖 core + OCCT 显示栈 + Qt6::Widgets）
        ├─ OccScene       V3d_Viewer + AIS_Context；文档→AIS 投影与增量同步
        ├─ ViewWidget     原生句柄→WNT_Window；Qt 事件手动驱动相机/拾取
        ├─ DocQtBridge    C++ 观察者→Qt 信号（队列投递，可跨线程）
        └─ MainWindow     组合根：装配树/属性面板/工具栏

tests/  facet_tests —— core 集成测试（STEP 往返、事件管线、撤销方向）
```

### 所有权与生命周期约定

- `Document` 拥有 `TDocStd_Document`（OCCT 引用计数句柄）；观察者是裸指针，**析构前必须退订**（桥/场景析构函数自动完成）。
- `MainWindow` 成员声明顺序 = 依赖顺序：`Document` → `OccScene` → `DocQtBridge`；析构反序，保证桥先于文档注销。
- AIS 对象由 `AIS_InteractiveContext` 管理，场景侧仅持有 entry→对象映射。
- 事件回调内只读；一切写操作走 `Document` 命令（防重入事务/通知风暴）。

### 事件管线

`Document` 在 commit/undo/redo 后解析 `TDF_Delta`（`AttributeDeltas()`，
按 `TDF_DeltaOnAddition/OnModification/OnRemoval` 分型），发布
`DocChange{added, modified, removed, attrChanges}`；undo 时增删集合反转。
`OccScene` 同步收事件做 AIS reconcile（Loaded 全量重建），Qt 侧经桥以信号
分发到树/属性面板。delta 取栈采用"新元素识别"（与旧首尾快照比对），
不依赖栈的插入端实现细节。

### 已知边界（v1）

- 装载为同步（大文件会短暂等待）；异步加载是预留扩展点（桥已按队列投递设计）。
- 可见性作用在"显示根"粒度；装配内单实例隐藏需把 XCAFPrs_AISObject 拆到实例级。
- 高 DPI：拾取/手势坐标已乘 `devicePixelRatioF` 并做 Y 翻转。

## 构建（本机路径写死为默认值，可覆盖）

```bash
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
```

- 应用：`build/bin/Release/facet_app.exe`（OCCT/Qt/第三方 DLL 已按配置拷贝至同目录）
- 测试：`build/tests/Release/facet_tests.exe` 或 `ctest --test-dir build -C Release`
- 依赖路径可用 `-DFACET_OCCT_ROOT=... -DFACET_QT_ROOT=... -DFACET_OCCT_3RDPARTY=...` 覆盖

## 运行

直接启动后 "打开 STEP…"；或命令行传文件：`facet_app.exe D:\model.step`
（OCCT 自带样例：`F:/dev/occ8.0.1/opencascade/data/step/screw.step`）。
