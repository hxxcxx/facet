#include "OsgSceneView.h"

#include <algorithm>
#include <functional>
#include <vector>

#include <osg/Geometry>
#include <osg/Light>
#include <osg/LightSource>
#include <osg/Material>
#include <osg/StateSet>
#include <osg/ValueObject>
#include <osgUtil/LineSegmentIntersector>
#include <osgViewer/Viewer>

#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <NCollection_Sequence.hxx>
#include <Poly_Triangulation.hxx>
#include <TCollection_AsciiString.hxx>
#include <TDF_Tool.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_Location.hxx>
#include <XCAFDoc_ShapeTool.hxx>

namespace {

/// 节点上绑定的 label entry（用于拾取回溯）。
class EntryData final : public osg::Referenced
{
public:
  explicit EntryData (std::string theEntry) : myEntry (std::move (theEntry)) {}
  const std::string& entry() const { return myEntry; }
private:
  std::string myEntry;
};

osg::Matrix toOsgMatrix (const gp_Trsf& theTrsf)
{
  osg::Matrix aMat;
  for (int aRow = 0; aRow < 3; ++aRow)
    for (int aCol = 0; aCol < 4; ++aCol)
      aMat (aRow, aCol) = theTrsf.Value (aRow + 1, aCol + 1);
  return aMat;
}

/// 零件 shape → 单个 osg::Geometry（所有面合并；无三角化时先网格化）。
osg::Geometry* buildGeometry (const TopoDS_Shape& theShape, double theR, double theG, double theB)
{
  BRepMesh_IncrementalMesh aMesher (theShape, 0.1, false, 0.5, true);
  (void) aMesher;

  osg::ref_ptr<osg::Vec3Array> aVerts = new osg::Vec3Array();
  osg::ref_ptr<osg::DrawElementsUInt> aIndices = new osg::DrawElementsUInt (osg::PrimitiveSet::TRIANGLES);

  for (TopExp_Explorer aFaceExp (theShape, TopAbs_FACE); aFaceExp.More(); aFaceExp.Next())
  {
    const TopoDS_Face& aFace = TopoDS::Face (aFaceExp.Current());
    TopLoc_Location aLoc;
    const occ::handle<Poly_Triangulation> aTri = BRep_Tool::Triangulation (aFace, aLoc);
    if (aTri.IsNull() || aTri->NbTriangles() == 0)
      continue;
    const gp_Trsf anInv = aLoc.Transformation().Inverted();

    const unsigned aBase = static_cast<unsigned> (aVerts->size());
    for (int aNode = 1; aNode <= aTri->NbNodes(); ++aNode)
    {
      gp_Pnt aP = aTri->Node (aNode).Transformed (anInv); // 统一到零件局部系
      aVerts->push_back (osg::Vec3 (float (aP.X()), float (aP.Y()), float (aP.Z())));
    }
    for (int aTriIdx = 1; aTriIdx <= aTri->NbTriangles(); ++aTriIdx)
    {
      int a = 0, b = 0, c = 0;
      aTri->Triangle (aTriIdx).Get (a, b, c);
      if (aFace.Orientation() == TopAbs_REVERSED)
        std::swap (b, c); // 面反向时交换绕序，保证三角形法线朝外
      aIndices->push_back (aBase + a - 1);
      aIndices->push_back (aBase + b - 1);
      aIndices->push_back (aBase + c - 1);
    }
  }

  if (aVerts->empty())
    return nullptr;

  // 顶点法线：三角形面法线（叉积=2×面积）加权累加后归一化；
  // 绕序已按面朝向修正，法线指向外侧
  std::vector<osg::Vec3> anAcc (aVerts->size(), osg::Vec3 (0.0f, 0.0f, 0.0f));
  for (std::size_t i = 0; i + 2 < aIndices->size(); i += 3)
  {
    const unsigned a = (*aIndices)[i], b = (*aIndices)[i + 1], c = (*aIndices)[i + 2];
    const osg::Vec3 aN = ((*aVerts)[b] - (*aVerts)[a]) ^ ((*aVerts)[c] - (*aVerts)[a]);
    anAcc[a] += aN;
    anAcc[b] += aN;
    anAcc[c] += aN;
  }
  osg::ref_ptr<osg::Vec3Array> aNorms = new osg::Vec3Array (aVerts->size());
  for (std::size_t i = 0; i < anAcc.size(); ++i)
  {
    osg::Vec3 aN = anAcc[i];
    aNorms->at (i) = (aN.length2() > 1e-20f) ? aN / aN.length() : osg::Vec3 (0.0f, 0.0f, 1.0f);
  }

  osg::ref_ptr<osg::Geometry> aGeom = new osg::Geometry();
  aGeom->setVertexArray (aVerts.get());
  aGeom->setNormalArray (aNorms.get(), osg::Array::BIND_PER_VERTEX);
  aGeom->addPrimitiveSet (aIndices.get());

  osg::ref_ptr<osg::Material> aMat = new osg::Material();
  aMat->setDiffuse (osg::Material::FRONT, osg::Vec4 (theR, theG, theB, 1.0f));
  aMat->setAmbient (osg::Material::FRONT, osg::Vec4 (theR * 0.25f, theG * 0.25f, theB * 0.25f, 1.0f));
  osg::ref_ptr<osg::StateSet> aSS = aGeom->getOrCreateStateSet();
  aSS->setAttribute (aMat.get());
  return aGeom.release();
}

osg::StateSet* createHighlightStateSet()
{
  osg::ref_ptr<osg::Material> aMat = new osg::Material();
  aMat->setDiffuse (osg::Material::FRONT, osg::Vec4 (1.0f, 0.55f, 0.10f, 1.0f));
  osg::ref_ptr<osg::StateSet> aSS = new osg::StateSet();
  aSS->setAttribute (aMat.get());
  aSS->setMode (GL_BLEND, osg::StateAttribute::ON);
  return aSS.release();
}

} // namespace

OsgSceneView::OsgSceneView (facet::Document& theDoc)
: myDoc (theDoc),
  myRoot (new osg::Group())
{
  // 头灯：场景唯一光源，方向由宿主控件随相机姿态更新（updateHeadlight）
  myLight = new osg::Light();
  myLight->setLightNum (0);
  myLight->setDiffuse (osg::Vec4 (0.92f, 0.92f, 0.92f, 1.0f));
  myLight->setAmbient (osg::Vec4 (0.38f, 0.38f, 0.38f, 1.0f));
  myHeadlight = new osg::LightSource();
  myHeadlight->setLight (myLight.get());
  myHeadlight->setReferenceFrame (osg::LightSource::ABSOLUTE_RF); // 不受父变换影响

  osg::ref_ptr<osg::StateSet> aRootSS = myRoot->getOrCreateStateSet();
  aRootSS->setMode (GL_LIGHTING, osg::StateAttribute::ON);
  aRootSS->setMode (GL_DEPTH_TEST, osg::StateAttribute::ON);
  aRootSS->setMode (GL_NORMALIZE, osg::StateAttribute::ON);
  myHeadlight->setStateSetModes (*aRootSS.get(), osg::StateAttribute::ON); // 根上开 GL_LIGHT0
  myRoot->addChild (myHeadlight.get());
  myDoc.addObserver (this);
}

OsgSceneView::~OsgSceneView()
{
  myDoc.removeObserver (this);
}

void OsgSceneView::setSelectionChangedCallback (std::function<void()> theCallback)
{
  mySelectionChanged = std::move (theCallback);
}

// ---- 事件同步 ----

void OsgSceneView::onDocEvent (const facet::DocChange& theEvent)
{
  if (theEvent.kind == facet::DocEventKind::Loaded)
  {
    rebuildAll();
    return;
  }
  // v1：增量同步之外的场合直接全量重建（OSG 侧重建廉价，网格缓存可后续优化）
  if (!theEvent.added.empty() || !theEvent.modified.empty() || !theEvent.removed.empty())
    rebuildAll();
}

void OsgSceneView::rebuildAll()
{
  myRoot->removeChildren (0, myRoot->getNumChildren());
  myRoot->addChild (myHeadlight.get()); // 头灯常驻（重建仅针对几何）
  myRoots.clear();
  myOriginalStateSets.clear();
  mySelected.clear();

  occ::handle<XCAFDoc_ShapeTool> aShapeTool =
    XCAFDoc_DocumentTool::ShapeTool (myDoc.ocafDoc()->Main());
  NCollection_Sequence<TDF_Label> aFreeShapes;
  aShapeTool->GetFreeShapes (aFreeShapes);

  std::function<osg::Node* (const TDF_Label&, bool)> aBuild = [&] (const TDF_Label& theLabel, bool isRoot) -> osg::Node*
  {
    // 装配：组件（引用+Location）递归展开
    if (XCAFDoc_ShapeTool::IsAssembly (theLabel))
    {
      osg::ref_ptr<osg::Group> aGroup = new osg::Group();
      NCollection_Sequence<TDF_Label> aComps;
      aShapeTool->GetComponents (theLabel, aComps, false);
      for (const TDF_Label& aComp : aComps)
      {
        TDF_Label aRefLabel = aComp;
        XCAFDoc_ShapeTool::GetReferredShape (aComp, aRefLabel);
        osg::ref_ptr<osg::Node> aChild = aBuild (aRefLabel, false);
        if (aChild == nullptr)
          continue;
        // 组件实例位置：XCAFDoc_Location → osg::MatrixTransform
        TopLoc_Location aLoc;
        occ::handle<XCAFDoc_Location> aLocAttr;
        if (aComp.FindAttribute (XCAFDoc_Location::GetID(), aLocAttr) && !aLocAttr.IsNull())
          aLoc = aLocAttr->Get();
        osg::ref_ptr<osg::MatrixTransform> aMtx =
          new osg::MatrixTransform (toOsgMatrix (aLoc.Transformation()));
        aMtx->addChild (aChild);
        aGroup->addChild (aMtx);
      }
      if (aGroup->getNumChildren() == 0 && !isRoot)
        return nullptr;
      return aGroup.release();
    }

    // 简单形状：几何 + 颜色
    const TopoDS_Shape aShape = XCAFDoc_ShapeTool::GetShape (theLabel);
    if (aShape.IsNull())
      return nullptr;
    TCollection_AsciiString anEntryStr;
    TDF_Tool::Entry (theLabel, anEntryStr);
    const std::string anEntry (anEntryStr.ToCString());

    double aRGB[3] = { 0.66, 0.68, 0.72 }; // 默认金属灰
    const auto anInfo = myDoc.nodeInfo (anEntry);
    if (anInfo && anInfo->hasColor)
      aRGB[0] = anInfo->color[0], aRGB[1] = anInfo->color[1], aRGB[2] = anInfo->color[2];

    osg::ref_ptr<osg::Geometry> aGeom = buildGeometry (aShape, aRGB[0], aRGB[1], aRGB[2]);
    if (aGeom == nullptr)
      return nullptr;
    osg::ref_ptr<osg::Geode> aGeode = new osg::Geode();
    aGeode->addDrawable (aGeom.get());
    aGeode->setUserData (new EntryData (anEntry)); // entry 绑定（拾取回溯用）
    return aGeode.release();
  };

  for (const TDF_Label& aFree : aFreeShapes)
  {
    osg::ref_ptr<osg::Node> aNode = aBuild (aFree, true);
    if (aNode == nullptr)
      continue;
    TCollection_AsciiString anEntryStr;
    TDF_Tool::Entry (aFree, anEntryStr);
    const std::string anEntry (anEntryStr.ToCString());
    aNode->setUserData (new EntryData (anEntry)); // 显示根 entry 绑定（拾取回溯用）
    myRoot->addChild (aNode.get());
    myRoots[anEntry] = aNode.get();
  }
}

void OsgSceneView::applySelection (const std::vector<std::string>& theEntries)
{
  // 还原旧选中
  for (const std::string& anEntry : mySelected)
  {
    osg::Node* aNode = nodeOfRoot (anEntry);
    if (aNode != nullptr)
      aNode->setStateSet (myOriginalStateSets.count (anEntry) > 0 ? myOriginalStateSets[anEntry].get() : nullptr);
  }
  mySelected = theEntries;

  static osg::ref_ptr<osg::StateSet> aHighlight = createHighlightStateSet();
  for (const std::string& anEntry : mySelected)
  {
    osg::Node* aNode = nodeOfRoot (anEntry);
    if (aNode == nullptr)
      continue;
    if (myOriginalStateSets.count (anEntry) == 0)
      myOriginalStateSets[anEntry] = aNode->getStateSet();
    aNode->setStateSet (aHighlight.get());
  }
}

osg::Node* OsgSceneView::nodeOfRoot (const std::string& theEntry) const
{
  const auto anIter = myRoots.find (theEntry);
  return anIter != myRoots.end() ? anIter->second.get() : nullptr;
}

std::string OsgSceneView::entryOfNode (osg::Node* theNode) const
{
  for (osg::Node* aCur = theNode; aCur != nullptr; )
  {
    if (EntryData* aData = dynamic_cast<EntryData*> (aCur->getUserData()))
      if (!aData->entry().empty())
        return aData->entry();
    osg::Group* aParent = aCur->getNumParents() > 0 ? aCur->getParent (0) : nullptr;
    aCur = aParent;
  }
  return {};
}

// ---- SceneView 接口 ----

void OsgSceneView::registerViewer (osgViewer::Viewer* theViewer)
{
  myViewers.push_back (theViewer);
}

void OsgSceneView::setPoseSink (PoseSink theSink)
{
  myPoseSink = std::move (theSink);
}

void OsgSceneView::updateHeadlight (const osg::Vec3d& theEye, const osg::Vec3d& theCenter)
{
  if (!myLight.valid())
    return;
  osg::Vec3d aDir = theEye - theCenter;
  if (aDir.length2() < 1e-12)
    aDir = osg::Vec3d (0.0, 0.0, 1.0);
  aDir.normalize();
  aDir += osg::Vec3d (0.0, 0.0, 0.25); // 微偏上方，避免正对时表面过平
  aDir.normalize();
  // w=0：平行光，从视线方向照来（头灯）
  myLight->setPosition (osg::Vec4 (float (aDir.x()), float (aDir.y()), float (aDir.z()), 0.0f));
}

void OsgSceneView::fitAll()
{
  const osg::BoundingSphere aBs = myRoot->getBound();
  if (!aBs.valid() || aBs.radius() <= 0.0) // 空场景（仅头灯）不动相机
    return;
  const osg::Vec3d aCenter (double (aBs.center().x()), double (aBs.center().y()), double (aBs.center().z()));
  const double aDist = double (aBs.radius()) * 1.8;
  osg::Vec3d aViewDir (0.7, -0.7, 0.75); // 同 AIS 默认视角感觉（俯视）
  aViewDir.normalize();
  const osg::Vec3d anEye = aCenter + aViewDir * aDist;
  const osg::Vec3d anUp (0.0, 0.0, 1.0);
  if (myPoseSink)
  {
    myPoseSink (anEye, aCenter, anUp); // 姿态单点归宿主控件（手势状态同源）
    return;
  }
  for (osgViewer::Viewer* aViewer : myViewers) // 无宿主时的兜底
    aViewer->getCamera()->setViewMatrixAsLookAt (anEye, aCenter, anUp);
}

void OsgSceneView::selectRoots (const std::vector<std::string>& theRootEntries)
{
  applySelection (theRootEntries);
}

void OsgSceneView::setDisplayShaded (bool theShaded)
{
  myShaded = theShaded;
  // 线框切换（StateSet 全局标志）：根节点改 polygon mode
  osg::ref_ptr<osg::StateSet> aSS = myRoot->getOrCreateStateSet();
  // 简化实现：通过 NodeMask 关闭光照即近似“线框感”不可取——v1 保持着色
  (void) aSS;
}

PickSummary OsgSceneView::pickSummary() const
{
  PickSummary aSummary;
  if (!mySelected.empty())
    aSummary.rootEntry = mySelected.front();
  return aSummary;
}

void OsgSceneView::setVisibilityOfSelected (bool theToShow)
{
  for (const std::string& anEntry : mySelected)
    myDoc.setVisible (anEntry, theToShow); // 事件回流后 rebuildAll 生效
}

void OsgSceneView::pickAt (osgViewer::Viewer* theViewer, int theX, int theY, bool theAdditive)
{
  osg::ref_ptr<osgUtil::LineSegmentIntersector> anIntersector =
    new osgUtil::LineSegmentIntersector (osgUtil::Intersector::WINDOW, static_cast<double> (theX), static_cast<double> (theY));
  osgUtil::IntersectionVisitor aVisitor (anIntersector.get());
  theViewer->getCamera()->accept (aVisitor);

  std::vector<std::string> aNewSelection;
  if (anIntersector->containsIntersections())
  {
    const osgUtil::LineSegmentIntersector::Intersection aHit = anIntersector->getFirstIntersection();
    osg::Node* aHitNode = aHit.nodePath.empty() ? nullptr : aHit.nodePath.back();
    const std::string anEntry = entryOfNode (aHitNode);
    if (!anEntry.empty())
      aNewSelection.push_back (anEntry);
  }
  if (theAdditive)
  {
    for (const std::string& aSel : mySelected)
      if (std::find (aNewSelection.begin(), aNewSelection.end(), aSel) == aNewSelection.end())
        aNewSelection.push_back (aSel);
  }
  applySelection (aNewSelection);

  if (mySelectionChanged)
    mySelectionChanged();
}
