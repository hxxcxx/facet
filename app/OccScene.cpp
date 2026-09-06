#include "OccScene.h"

#include <AIS_AnimationCamera.hxx>
#include <AIS_Shape.hxx>
#include <Graphic3d_Camera.hxx>
#include <Graphic3d_TransformPers.hxx>
#include <OpenGl_GraphicDriver.hxx>
#include <Prs3d_Drawer.hxx>
#include <Prs3d_TypeOfHighlight.hxx>
#include <Quantity_Color.hxx>
#include <SelectMgr_EntityOwner.hxx>
#include <StdSelect_BRepOwner.hxx>
#include <TDF_Tool.hxx>
#include <TopAbs.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <XCAFPrs_AISObject.hxx>

OccScene::OccScene (facet::Document& theDoc)
: myDoc (theDoc)
{
  // Windows 桌面无需显式 DisplayConnection；驱动交由视图窗口的 GL 上下文使用
  occ::handle<OpenGl_GraphicDriver> aDriver = new OpenGl_GraphicDriver (nullptr);
  myViewer = new V3d_Viewer (aDriver);
  myViewer->SetDefaultLights();
  myViewer->SetLightOn(); // 激活默认灯光（缺省只定义不点亮，视图会渲染成黑）

  myContext = new AIS_InteractiveContext (myViewer);

  // 显示模式与高亮样式（区分 hover 与选中）
  myContext->SetDisplayMode (AIS_Shaded, false);
  // 悬停：浅白描边感；选中：醒目橙色（改现有 Drawer，遵循官方 Tip 避免重建样式）
  myContext->HighlightStyle (Prs3d_TypeOfHighlight_Dynamic)->SetColor (Quantity_Color (0.92, 0.94, 1.00, Quantity_TOC_RGB));
  myContext->SelectionStyle()->SetColor (Quantity_Color (1.00, 0.55, 0.10, Quantity_TOC_RGB));

  // ViewCube 导航立方体：锚定右下角；锚点为对象原点，正偏移把它移入视口
  myViewCube = new AIS_ViewCube();
  myViewCube->SetTransformPersistence (
    new Graphic3d_TransformPers (Graphic3d_TMF_TriedronPers, Aspect_TOTP_RIGHT_LOWER, NCollection_Vec2<int> (100, 100)));
  myContext->Display (myViewCube, false);

  myDoc.addObserver (this);
}

void OccScene::bindViewCubeAnimation (const occ::handle<V3d_View>& theView)
{
  // ViewCube 的转向动画作用于指定视图的相机（未绑定时 StartAnimation 无效果）
  myViewCube->SetViewAnimation (new AIS_AnimationCamera ("ViewCube", theView));
}

void OccScene::registerView (const occ::handle<V3d_View>& theView)
{
  bindViewCubeAnimation (theView);
  myViews.push_back (theView);
}

void OccScene::fitAll()
{
  for (const occ::handle<V3d_View>& aView : myViews)
  {
    if (!aView.IsNull())
    {
      aView->FitAll();
      aView->ZFitAll();
    }
  }
}

bool OccScene::startViewCubeAnimation (const occ::handle<AIS_ViewCubeOwner>& theOwner)
{
  myViewCube->StartAnimation (theOwner);
  return myViewCube->HasAnimation();
}

bool OccScene::stepViewCubeAnimation()
{
  if (!myViewCube->HasAnimation())
    return false;
  myViewCube->UpdateAnimation (true); // 每步进一次即刷新视图
  return myViewCube->HasAnimation();
}

OccScene::~OccScene()
{
  myDoc.removeObserver (this);
}

// ---- 事件同步 ----

void OccScene::onDocEvent (const facet::DocChange& theEvent)
{
  if (theEvent.kind == facet::DocEventKind::Loaded)
  {
    rebuildAll();
    return;
  }
  if (theEvent.added.empty() && theEvent.modified.empty() && theEvent.removed.empty())
    return;

  for (const std::string& anEntry : theEvent.removed)
    removeRoot (anEntry);
  for (const std::string& anEntry : theEvent.modified)
    refreshRoot (anEntry);
  for (const std::string& anEntry : theEvent.added)
  {
    // 新增 label：仅当其自身就是显示根（自由形状）时建立显示对象
    if (myRoots.find (anEntry) != myRoots.end())
      continue;
    const std::string aRoot = myDoc.rootEntryOf (anEntry);
    if (aRoot == anEntry)
      displayRoot (anEntry);
    else if (!aRoot.empty())
      refreshRoot (aRoot); // 归属到既有根（如装配新增组件）
  }
  myContext->UpdateCurrentViewer();
}

void OccScene::rebuildAll()
{
  myContext->RemoveAll (false);
  myRoots.clear();
  myContext->Display (myViewCube, false); // RemoveAll 会移除 ViewCube，重新挂回
  myDoc.walkTree ([this] (const facet::Document::NodeInfo& theNode, int /*theDepth*/, bool /*theHasChildren*/)
  {
    if (theNode.entry.empty() || myDoc.rootEntryOf (theNode.entry) != theNode.entry)
      return;
    displayRoot (theNode.entry);
  });
  myContext->UpdateCurrentViewer();
}

void OccScene::displayRoot (const std::string& theEntry)
{
  auto aLabelOpt = myDoc.labelOf (theEntry);
  if (!aLabelOpt)
    return;
  occ::handle<XCAFPrs_AISObject> anObject = new XCAFPrs_AISObject (*aLabelOpt);

  // 边是一维图元，提高拾取容差（像素）
  myContext->SetSelectionSensitivity (anObject, AIS_Shape::SelectionMode (TopAbs_EDGE), 8);
  applySelectionModeToObject (anObject);
  // 新对象默认自身线框模式，需显式跟随全局显示模式
  myContext->SetDisplayMode (anObject, myShaded ? AIS_Shaded : AIS_WireFrame, false);
  myContext->Display (anObject, false);
  myRoots[theEntry] = anObject;
}

void OccScene::removeRoot (const std::string& theEntry)
{
  auto anIter = myRoots.find (theEntry);
  if (anIter != myRoots.end())
  {
    myContext->Remove (anIter->second, false);
    myRoots.erase (anIter);
    return;
  }
  // 被移除的是子 label：其所属显示根整体刷新
  const std::string aRoot = myDoc.rootEntryOf (theEntry);
  if (!aRoot.empty() && aRoot != theEntry)
    refreshRoot (aRoot);
}

void OccScene::refreshRoot (const std::string& theEntry)
{
  const std::string aRoot = myDoc.rootEntryOf (theEntry);
  if (aRoot.empty())
    return;
  auto anIter = myRoots.find (aRoot);
  if (anIter == myRoots.end())
    return;

  const auto anInfoOpt = myDoc.nodeInfo (aRoot);
  if (anInfoOpt && !anInfoOpt->isVisible)
    myContext->Erase (anIter->second, false);
  else
  {
    // XCAFPrs_AISObject 重算即重新从 label 读取形状/颜色/名称
    myContext->Redisplay (anIter->second, false);
    myContext->Display (anIter->second, false);
  }
}

occ::handle<AIS_InteractiveObject> OccScene::objectOfRoot (const std::string& theEntry) const
{
  auto anIter = myRoots.find (theEntry);
  return anIter != myRoots.end() ? anIter->second : occ::handle<AIS_InteractiveObject>();
}

// ---- 选择 ----

void OccScene::setSelectionChangedCallback (std::function<void()> theCallback)
{
  mySelectionChangedCallback = std::move (theCallback);
}

void OccScene::notifySelectionChanged() const
{
  if (mySelectionChangedCallback)
    mySelectionChangedCallback();
}

void OccScene::setSelectionMode (SelectionMode theMode)
{
  if (myMode == theMode)
    return;
  myMode = theMode;
  myContext->Deactivate();
  int aMode = 0;
  switch (theMode)
  {
    case SelectionMode::Part: aMode = 0;                                        break;
    case SelectionMode::Face: aMode = AIS_Shape::SelectionMode (TopAbs_FACE);   break;
    case SelectionMode::Edge: aMode = AIS_Shape::SelectionMode (TopAbs_EDGE);   break;
  }
  if (aMode == 0)
    myContext->Activate (0, false);
  else
    myContext->Activate (aMode, false);
  myContext->UpdateCurrentViewer();
}

void OccScene::applySelectionModeToObject (const occ::handle<AIS_InteractiveObject>& theObject) const
{
  switch (myMode)
  {
    case SelectionMode::Part: break; // Display 后默认模式即生效
    case SelectionMode::Face: myContext->Activate (theObject, AIS_Shape::SelectionMode (TopAbs_FACE), false); break;
    case SelectionMode::Edge: myContext->Activate (theObject, AIS_Shape::SelectionMode (TopAbs_EDGE), false); break;
  }
}

void OccScene::setDisplayShaded (bool theShaded)
{
  if (myShaded == theShaded)
    return;
  myShaded = theShaded;
  myContext->SetDisplayMode (theShaded ? AIS_Shaded : AIS_WireFrame, true);
}

void OccScene::setVisibilityOfSelected (bool theToShow)
{
  for (const std::string& anEntry : selectedRootEntries())
    myDoc.setVisible (anEntry, theToShow); // 事件回流后由 refreshRoot 生效
}

void OccScene::selectRoots (const std::vector<std::string>& theRootEntries)
{
  myContext->ClearSelected (false);
  for (const std::string& anEntry : theRootEntries)
  {
    occ::handle<AIS_InteractiveObject> anObject = objectOfRoot (anEntry);
    if (!anObject.IsNull())
      myContext->SetSelected (anObject, true);
  }
  myContext->UpdateCurrentViewer();
}

std::vector<std::string> OccScene::selectedRootEntries() const
{
  std::vector<std::string> aResult;
  for (myContext->InitSelected(); myContext->MoreSelected(); myContext->NextSelected())
  {
    const occ::handle<SelectMgr_EntityOwner> anOwner = myContext->SelectedOwner();
    const occ::handle<AIS_InteractiveObject> anObject =
      anOwner.IsNull() ? occ::handle<AIS_InteractiveObject>() : occ::down_cast<AIS_InteractiveObject> (anOwner->Selectable());
    if (anObject.IsNull())
      continue;
    for (const auto& aPair : myRoots)
      if (aPair.second == anObject)
      {
        bool isDup = false;
        for (const auto& e : aResult) if (e == aPair.first) { isDup = true; break; }
        if (!isDup)
          aResult.push_back (aPair.first);
        break;
      }
  }
  return aResult;
}

PickSummary OccScene::pickSummary() const
{
  PickSummary aSummary;
  const auto aRoots = selectedRootEntries();
  if (aRoots.empty())
    return aSummary;
  aSummary.rootEntry = aRoots.front();

  // 面/边模式下补充子形状归属信息
  if (myContext->HasSelectedShape())
  {
    const TopoDS_Shape aSub = myContext->SelectedShape();
    if (!aSub.IsNull())
    {
      aSummary.subShapeKind = TopAbs::ShapeTypeToString (aSub.ShapeType());
      const std::string aPartEntry = myDoc.resolveShapeEntry (aSub);
      if (!aPartEntry.empty())
      {
        const auto anInfo = myDoc.nodeInfo (aPartEntry);
        if (anInfo)
          aSummary.partNameUtf8 = anInfo->nameUtf8;
      }
    }
  }
  return aSummary;
}
