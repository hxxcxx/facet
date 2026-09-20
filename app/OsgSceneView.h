// facet/app — OSG 渲染后端：XCAF→OSG 网格桥 + 事件同步 + 整体拾取。
// SceneView 接口的 OpenSceneGraph 实现（与 OccScene 平级，订阅同一文档）。
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include <osg/Group>
#include <osg/MatrixTransform>
#include <osg/Node>
#include <osg/Vec3d>
#include <osg/ref_ptr>

#include <facet/Document.h>

#include "SceneView.h"

namespace osgViewer { class Viewer; }
namespace osg { class Light; class LightSource; }

/// v1 语义：
/// - 显示根（自由形状）→ 一个 osg::MatrixTransform 子树；装配递归展开，
///   组件实例的 XCAFDoc_Location → osg::MatrixTransform；
/// - 零件几何：BRepMesh 三角化 → 单个 osg::Geometry（顶点/法线/索引），
///   颜色来自 XCAF（无色则默认灰），节点 userData 绑定 label entry；
/// - 选择：整体粒度（点选→三角形→节点路径回溯 entry），
///   高亮 = 换橙色材质（恢复时还原原 StateSet）；
/// - Face/Edge 选择模式暂映射为整体（接口保持，行为降级）。
class OsgSceneView final : public SceneView, public facet::IDocObserver
{
public:
  explicit OsgSceneView (facet::Document& theDoc);
  ~OsgSceneView() override;

  OsgSceneView (const OsgSceneView&) = delete;
  OsgSceneView& operator= (const OsgSceneView&) = delete;

  // SceneView 接口
  void setSelectionChangedCallback (std::function<void()> theCallback) override;
  void fitAll() override;
  void selectRoots (const std::vector<std::string>& theRootEntries) override;
  std::vector<std::string> selectedRootEntries() const override { return mySelected; }
  void setDisplayShaded (bool theShaded) override;
  void setSelectionMode (SelectionMode theMode) override { myMode = theMode; }
  SelectionMode selectionMode() const override { return myMode; }
  PickSummary pickSummary() const override;
  void setVisibilityOfSelected (bool theToShow) override;

  // ---- OSG 侧（由 OsgViewWidget 调用）----
  osg::Group* sceneRoot() const { return myRoot.get(); }

  /// 注册持有场景根的 viewer（fitAll 等多视图操作遍历之）。
  void registerViewer (osgViewer::Viewer* theViewer);

  /// 相机姿态接收器：fitAll 算出的 eye/center/up 交给宿主控件落地，
  /// 相机状态（含手势）单点归 OsgViewWidget，场景侧只负责计算。
  using PoseSink = std::function<void (const osg::Vec3d&, const osg::Vec3d&, const osg::Vec3d&)>;
  void setPoseSink (PoseSink theSink);

  /// 相机姿态变化后同步头灯方向（平行光跟随视线，同 AIS 手感）。
  void updateHeadlight (const osg::Vec3d& theEye, const osg::Vec3d& theCenter);

  /// 视口内拾取：屏幕坐标 → 射线求交 → 回溯 entry → 更新选中并触发回调。
  void pickAt (osgViewer::Viewer* theViewer, int theX, int theY, bool theAdditive);

private:
  // facet::IDocObserver
  void onDocEvent (const facet::DocChange& theEvent) override;

  void rebuildAll();
  void applySelection (const std::vector<std::string>& theEntries);
  osg::Node* nodeOfRoot (const std::string& theEntry) const;
  std::string entryOfNode (osg::Node* theNode) const;

  facet::Document& myDoc;
  osg::ref_ptr<osg::Group> myRoot;
  osg::ref_ptr<osg::LightSource> myHeadlight; ///< 场景唯一光源（挂在根下）
  osg::ref_ptr<osg::Light>       myLight;
  std::map<std::string, osg::ref_ptr<osg::Node>> myRoots; ///< 显示根 entry → 节点
  std::map<std::string, osg::ref_ptr<osg::StateSet>> myOriginalStateSets; ///< 高亮前的原样
  std::vector<osgViewer::Viewer*> myViewers;  ///< 非拥有
  std::vector<std::string> mySelected;
  std::function<void()>    mySelectionChanged;
  PoseSink                 myPoseSink;
  SelectionMode            myMode   = SelectionMode::Part;
  bool                     myShaded = true;
};
