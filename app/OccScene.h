// facet/app — 3D 场景：拥有 V3d_Viewer + AIS_InteractiveContext，
// 把 facet::Document 投影为 XCAFPrs_AISObject 并订阅事件做增量同步。
#pragma once

#include <map>
#include <string>
#include <vector>

#include <AIS_InteractiveContext.hxx>
#include <AIS_InteractiveObject.hxx>
#include <AIS_ViewCube.hxx>
#include <V3d_Viewer.hxx>
#include <V3d_View.hxx>

#include <facet/Document.h>

/// 选择粒度。
enum class SelectionMode
{
  Part, ///< 整体（label 级）
  Face, ///< 面
  Edge  ///< 边
};

/// 同步策略：
/// - Loaded 事件 → 全量重建显示；
/// - Committed/Undone/Redone → 按 removed/modified/added 增量 reconcile；
///   removed 的若是子 label 则等效为所属根的刷新（根对象才拥有显示）；
/// - 可见性（自定义 TDataStd_Integer 属性）驱动 ctx 的 Erase/Display。
///
/// 限制（v1 语义）：隐藏/显示作用在“显示根”粒度——XCAFPrs_AISObject
/// 以整棵装配子树为一个交互对象，暂不支持装配内单个实例的独立隐藏。
class OccScene final : public facet::IDocObserver
{
public:
  explicit OccScene (facet::Document& theDoc);
  ~OccScene() override;

  OccScene (const OccScene&) = delete;
  OccScene& operator= (const OccScene&) = delete;

  const occ::handle<V3d_Viewer>&             viewer()  const { return myViewer; }
  const occ::handle<AIS_InteractiveContext>& context() const { return myContext; }

  void          setSelectionMode (SelectionMode theMode);
  SelectionMode selectionMode() const { return myMode; }

  /// 启动 ViewCube 面点击的相机转向动画。
  /// @return 动画已开始（随后以 ~60fps 轮询 stepViewCubeAnimation 直至其返回 false）
  bool startViewCubeAnimation (const occ::handle<AIS_ViewCubeOwner>& theOwner);

  /// 步进 ViewCube 动画并刷新视图。
  /// @return TRUE = 动画未结束，需继续轮询
  bool stepViewCubeAnimation();

  /// 绑定 ViewCube 动画作用的视图（每个视图创建后调用一次）。
  void bindViewCubeAnimation (const occ::handle<V3d_View>& theView);

  /// ViewCube 对象（供视图层做屏幕空间拾取）。
  const occ::handle<AIS_ViewCube>& viewCube() const { return myViewCube; }

  void setDisplayShaded (bool theShaded);

  /// 对当前选中的显示根提交显示/隐藏命令（经文档事件回流生效）。
  void setVisibilityOfSelected (bool theToShow);

  /// 树面板点击 → 同步 AIS 选中。
  void selectRoots (const std::vector<std::string>& theRootEntries);

  /// 当前选中的显示根 entry（去重）。
  std::vector<std::string> selectedRootEntries() const;

  /// 点选摘要（供属性面板/状态栏）。
  struct PickSummary
  {
    std::string rootEntry;     ///< 显示根 entry（可能为空）
    std::string partNameUtf8;  ///< 面模式下子形状所属零件名（可空）
    std::string subShapeKind;  ///< "Face"/"Edge"（整体模式为空）
  };
  PickSummary pickSummary() const;

  // facet::IDocObserver
  void onDocEvent (const facet::DocChange& theEvent) override;

private:
  void rebuildAll();
  void displayRoot (const std::string& theEntry);
  void removeRoot  (const std::string& theEntry);
  void refreshRoot (const std::string& theEntry);
  occ::handle<AIS_InteractiveObject> objectOfRoot (const std::string& theEntry) const;
  void applySelectionModeToObject (const occ::handle<AIS_InteractiveObject>& theObject) const;

  facet::Document& myDoc;
  occ::handle<V3d_Viewer>             myViewer;
  occ::handle<AIS_InteractiveContext> myContext;
  occ::handle<AIS_ViewCube>           myViewCube;   ///< 右下角导航立方体
  std::map<std::string, occ::handle<AIS_InteractiveObject>> myRoots; ///< 显示根 entry → AIS 对象
  SelectionMode myMode   = SelectionMode::Part;
  bool          myShaded = true;   ///< 当前全局显示模式（新显示对象跟随）
};
