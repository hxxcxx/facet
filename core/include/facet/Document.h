// facet/core — XCAF/OCAF 文档门面：唯一写入口 + 事务 + 事件发布。
// 纯 C++，禁止依赖 Qt。
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <TDF_Label.hxx>
#include <TDocStd_Document.hxx>
#include <TopoDS_Shape.hxx>

#include <facet/DocChange.h>
#include <facet/IDocObserver.h>

namespace facet {

/// 应用文档。
///
/// 所有权与生命周期约定：
/// - 拥有底层 TDocStd_Document（OCCT 引用计数句柄，经 XCAFApp_Application 创建）；
/// - 观察者是裸指针（非拥有），观察者析构前必须退订；
/// - 单线程使用（GUI 线程）。装载大文件属于后续异步扩展点，
///   完成后须经事件总线 marshal 回 GUI 线程再发布事件。
///
/// 命令语义：所有写操作 = 一个事务 + 一个事件；undo/redo 后发布
/// 对应方向的事件（Undone 事件的增删集合已反转）。
/// loadStep/openDocument 会整体重建底层文档（撤销栈随之重置），
/// 以 Loaded 事件通知订阅方全量重建。
class Document
{
public:
  /// 装配树节点快照（只读查询的返回值，跨层传递安全）。
  struct NodeInfo
  {
    std::string entry;         ///< "0:1:1:2"
    std::string nameUtf8;      ///< TDataStd_Name（UTF-8，可为空）
    std::string shapeTypeName; ///< "Solid" / "Compound" / ...（可为空）
    bool isAssembly  = false;  ///< 装配（含组件）
    bool isReference = false;  ///< 装配中的实例（指向被引用零件）
    bool isVisible   = true;   ///< 自定义可见性属性（默认可见）
    bool hasColor    = false;
    double color[3]  = { 0.0, 0.0, 0.0 }; ///< RGB，hasColor 有效时
  };

public:
  Document();
  ~Document();

  Document (const Document&) = delete;
  Document& operator= (const Document&) = delete;

  // ---- 观察者（非拥有） ----
  void addObserver    (IDocObserver* theObserver);
  void removeObserver (IDocObserver* theObserver);

  // ---- 命令（唯一写入口；每个命令 = 一个事务 + 一个事件） ----
  bool loadStep     (const std::string& thePath);        ///< 导入 STEP（重建文档，撤销栈重置）
  bool saveDocument (const std::string& thePath);        ///< 持久化为 BinXCAF
  bool openDocument (const std::string& thePath);        ///< 打开 BinXCAF（重建文档，撤销栈重置）
  bool setName      (const std::string& theEntry, const std::string& theNameUtf8);
  bool setColor     (const std::string& theEntry, double theR, double theG, double theB);
  bool setVisible   (const std::string& theEntry, bool theToShow);
  bool undo();
  bool redo();

  // ---- 只读查询（不产生事件） ----
  bool        canUndo() const;
  bool        canRedo() const;
  std::string undoCommandName() const; ///< 下一次 undo 对应的命令名，无则空
  std::string redoCommandName() const;

  /// 先序遍历装配树（自由形状为根，引用展开为子节点）。
  /// 回调参数：节点、深度（根为 0）、是否含组件。
  void walkTree (const std::function<void (const NodeInfo&, int theDepth, bool theHasChildren)>& thePre) const;

  std::optional<NodeInfo> nodeInfo (const std::string& theEntry) const;

  /// 子形状（面/边/顶点，可携带 Location）→ 所属零件 label entry；未命中返回空串。
  /// 内部按 TShape 指针建立索引缓存：会话内 TShape 指针稳定，故缓存至文档结构变化。
  std::string resolveShapeEntry (const TopoDS_Shape& theSubShape) const;

  /// entry → 其所属自由形状（显示根）entry；自身即根则原样返回；无效则空。
  std::string rootEntryOf (const std::string& theEntry) const;

  /// entry → label（只读用途，如构造 XCAFPrs_AISObject）。
  std::optional<TDF_Label> labelOf (const std::string& theEntry) const;

  /// 底层文档只读访问。仅用于显示层读取；不得用于写入（写只走本类命令）。
  const occ::handle<TDocStd_Document>& ocafDoc() const { return myDoc; }

private:
  bool runCommand (const char* theName, const std::function<bool()>& theBody);

  void collectChange (const occ::handle<TDF_Delta>& theDelta, bool theInvert, DocChange& theChange) const;
  void notify (const DocChange& theEvent);

  bool resetDocument();          ///< 新建空文档（装载/打开前），撤销栈清零
  void publishLoaded (const std::string& theWhat);
  void invalidateShapeIndex() const { myShapeIndexDirty = true; }
  void ensureShapeIndex() const;
  NodeInfo makeNodeInfo (const TDF_Label& theLabel) const;

private:
  occ::handle<TDocStd_Document> myDoc;
  std::vector<IDocObserver*>    myObservers; ///< 非拥有
  std::vector<std::string>      myUndoNames; ///< 与 OCAF undo 栈同步的命令名（镜像）
  std::vector<std::string>      myRedoNames;

  mutable std::unordered_map<const void*, std::string> myShapeIndex; ///< TShape* → 零件 entry
  mutable bool myShapeIndexDirty = true;
};

} // namespace facet
