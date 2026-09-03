#include <facet/Document.h>

#include <facet/CommandScope.h>

#include <cstdio>
#include <filesystem>
#include <algorithm>

#include <IFSelect_ReturnStatus.hxx>
#include <NCollection_List.hxx>
#include <NCollection_Sequence.hxx>
#include <PCDM_ReaderStatus.hxx>
#include <PCDM_StoreStatus.hxx>
#include <Quantity_Color.hxx>
#include <Quantity_TypeOfColor.hxx>
#include <Standard_GUID.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <TCollection_AsciiString.hxx>
#include <TCollection_ExtendedString.hxx>
#include <TDataStd_Integer.hxx>
#include <TDataStd_Name.hxx>
#include <TDF_Attribute.hxx>
#include <TDF_AttributeDelta.hxx>
#include <TDF_Delta.hxx>
#include <TDF_DeltaOnAddition.hxx>
#include <TDF_DeltaOnModification.hxx>
#include <TDF_DeltaOnRemoval.hxx>
#include <TDF_Tool.hxx>
#include <TDocStd_Application.hxx>
#include <TopAbs.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Shape.hxx>
#include <XCAFApp_Application.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_ColorType.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>

namespace {

// 自定义可见性属性（挂 label，GUID 区分；0=隐藏 1=显示，缺省=显示）。
// OCCT 8.0 没有 per-label 的可见性 OCAF 属性，故用 GUID 标记的 TDataStd_Integer 承载，
// 事务/撤销/持久化由 OCAF 标准属性机制直接获得。
const Standard_GUID& visibilityGuid()
{
  static const Standard_GUID aGuid ("8e11c1d0-7a4b-4c8e-9f2d-fac700000001");
  return aGuid;
}

// ---- UTF-8 ↔ UTF-16 自包含转换（避免平台 API 与已弃用的 codecvt） ----

std::u16string utf8ToUtf16 (const std::string& theUtf8)
{
  std::u16string aRes;
  aRes.reserve (theUtf8.size());
  for (size_t i = 0; i < theUtf8.size();)
  {
    unsigned    aC   = static_cast<unsigned char> (theUtf8[i]);
    size_t      aLen = 1;
    unsigned    aCp  = 0xFFFD;
    if (aC < 0x80)       { aCp = aC;                 aLen = 1; }
    else if ((aC & 0xE0) == 0xC0) { aCp = aC & 0x1F; aLen = 2; }
    else if ((aC & 0xF0) == 0xE0) { aCp = aC & 0x0F; aLen = 3; }
    else if ((aC & 0xF8) == 0xF0) { aCp = aC & 0x07; aLen = 4; }
    for (size_t k = 1; k < aLen && (i + k) < theUtf8.size(); ++k)
    {
      unsigned aCc = static_cast<unsigned char> (theUtf8[i + k]);
      if ((aCc & 0xC0) != 0x80) { aCp = 0xFFFD; aLen = k; break; }
      aCp = (aCp << 6) | (aCc & 0x3F);
    }
    if (aCp > 0x10FFFF) { aCp = 0xFFFD; }
    if (aCp <= 0xFFFF)
      aRes.push_back (static_cast<char16_t> (aCp));
    else
    {
      aCp -= 0x10000;
      aRes.push_back (static_cast<char16_t> (0xD800 + (aCp >> 10)));
      aRes.push_back (static_cast<char16_t> (0xDC00 + (aCp & 0x3FF)));
    }
    i += aLen;
  }
  return aRes;
}

std::string utf16ToUtf8 (const char16_t* theData, size_t theLen)
{
  std::string aRes;
  if (theData == nullptr || theLen == 0) { return aRes; }
  aRes.reserve (theLen);
  auto anAppend = [&aRes] (unsigned theCp)
  {
    if (theCp <= 0x7F)
      aRes.push_back (static_cast<char> (theCp));
    else if (theCp <= 0x7FF)
    {
      aRes.push_back (static_cast<char> (0xC0 | (theCp >> 6)));
      aRes.push_back (static_cast<char> (0x80 | (theCp & 0x3F)));
    }
    else if (theCp <= 0xFFFF)
    {
      aRes.push_back (static_cast<char> (0xE0 | (theCp >> 12)));
      aRes.push_back (static_cast<char> (0x80 | ((theCp >> 6) & 0x3F)));
      aRes.push_back (static_cast<char> (0x80 | (theCp & 0x3F)));
    }
    else
    {
      aRes.push_back (static_cast<char> (0xF0 | (theCp >> 18)));
      aRes.push_back (static_cast<char> (0x80 | ((theCp >> 12) & 0x3F)));
      aRes.push_back (static_cast<char> (0x80 | ((theCp >> 6) & 0x3F)));
      aRes.push_back (static_cast<char> (0x80 | (theCp & 0x3F)));
    }
  };
  for (size_t i = 0; i < theLen; ++i)
  {
    char16_t anU = theData[i];
    if (anU >= 0xD800 && anU <= 0xDBFF && (i + 1) < theLen)
    {
      char16_t aV = theData[i + 1];
      if (aV >= 0xDC00 && aV <= 0xDFFF)
      {
        anAppend (0x10000 + ((static_cast<unsigned> (anU) - 0xD800) << 10) + (static_cast<unsigned> (aV) - 0xDC00));
        ++i;
        continue;
      }
    }
    anAppend (anU);
  }
  return aRes;
}

/// 从 delta 列表中找出“新加入的那一个”（与旧首尾快照比对，不依赖插入端）。
occ::handle<TDF_Delta> gainedDelta (const NCollection_List<occ::handle<TDF_Delta>>& theList,
                                    const occ::handle<TDF_Delta>&                   theOldFirst,
                                    const occ::handle<TDF_Delta>&                   theOldLast)
{
  if (theList.IsEmpty()) { return {}; }
  const occ::handle<TDF_Delta>& aFirst = theList.First();
  if (aFirst != theOldFirst && aFirst != theOldLast) { return aFirst; }
  const occ::handle<TDF_Delta>& aLast = theList.Last();
  if (aLast != theOldFirst && aLast != theOldLast) { return aLast; }
  if (theOldFirst.IsNull() && theOldLast.IsNull()) { return aFirst; } // 原列表为空
  return {};
}

/// 读取形状 label 的颜色（按 面/通用/曲线 顺序尝试带类型的重载）。
/// 注意：GetColor(L, color) 两参重载是“颜色定义表”查询，不是形状颜色，勿用。
bool getShapeColor (const TDF_Label& theLabel, Quantity_Color& theColor)
{
  const XCAFDoc_ColorType aTypes[3] = { XCAFDoc_ColorSurf, XCAFDoc_ColorGen, XCAFDoc_ColorCurv };
  for (XCAFDoc_ColorType aType : aTypes)
  {
    if (XCAFDoc_ColorTool::GetColor (theLabel, aType, theColor))
      return true;
  }
  return false;
}

} // namespace

namespace facet {

Document::Document()
{
  resetDocument();
}

Document::~Document()
{
  // 观察者各自退订；析构期间不再发布事件
}

// ---- 观察者 ----

void Document::addObserver (IDocObserver* theObserver)
{
  if (theObserver != nullptr)
    myObservers.push_back (theObserver);
}

void Document::removeObserver (IDocObserver* theObserver)
{
  myObservers.erase (std::remove (myObservers.begin(), myObservers.end(), theObserver), myObservers.end());
}

void Document::notify (const DocChange& theEvent)
{
  // 拷贝遍历：允许观察者在回调中安全退订
  const auto aSnapshot = myObservers;
  for (IDocObserver* anObserver : aSnapshot)
    anObserver->onDocEvent (theEvent);
}

// ---- 装载 / 持久化 ----

bool Document::resetDocument()
{
  occ::handle<XCAFApp_Application>        anApp = XCAFApp_Application::GetApplication();
  occ::handle<TDocStd_Document>           aNewDoc;
  static const char* const THE_FORMATS[] = { "BinXCAF", "XmlXCAF", "MDTV-XCAF" };
  for (const char* aFmt : THE_FORMATS)
  {
    try
    {
      anApp->NewDocument (aFmt, aNewDoc);
      if (!aNewDoc.IsNull()) { break; }
    }
    catch (const Standard_Failure&) { /* 尝试下一个格式 */ }
  }
  if (aNewDoc.IsNull()) { return false; }

  if (!myDoc.IsNull())
    anApp->Close (myDoc);
  myDoc = aNewDoc;
  // TDocStd 默认禁用 undo（上限 0）。注意实现为 (L>0)?L:0——负值同样被钳为禁用，
  // 头文件注释“负数不限”与实现不符，故用正数（100 步）。
  myDoc->SetUndoLimit (100);
  myUndoNames.clear();
  myRedoNames.clear();
  invalidateShapeIndex();
  return true;
}

bool Document::loadStep (const std::string& thePath)
{
  if (thePath.empty()) { return false; }

  STEPCAFControl_Reader aReader;
  aReader.SetNameMode  (true);
  aReader.SetColorMode (true);
  aReader.SetLayerMode (true);
  if (aReader.ReadFile (thePath.c_str()) != IFSelect_RetDone) { return false; }

  if (!resetDocument()) { return false; }

  try
  {
    if (!aReader.Transfer (myDoc)) { return false; }
  }
  catch (const Standard_Failure&)
  {
    return false;
  }

  occ::handle<XCAFDoc_ShapeTool> aShapeTool = XCAFDoc_DocumentTool::ShapeTool (myDoc->Main());
  NCollection_Sequence<TDF_Label> aRoots;
  aShapeTool->GetFreeShapes (aRoots);
  if (aRoots.IsEmpty()) { return false; }

  std::string aWhat;
  try { aWhat = std::filesystem::path (thePath).filename().string(); }
  catch (...) { /* 文件名解析失败不影响装载 */ }
  publishLoaded (aWhat.empty() ? std::string ("STEP") : aWhat);
  return true;
}

bool Document::saveDocument (const std::string& thePath)
{
  if (myDoc.IsNull() || thePath.empty()) { return false; }
  const std::u16string aPath16 = utf8ToUtf16 (thePath);
  try
  {
    const PCDM_StoreStatus aStatus =
      XCAFApp_Application::GetApplication()->SaveAs (myDoc, TCollection_ExtendedString (aPath16.c_str()));
    if (aStatus != PCDM_SS_OK) { std::fprintf (stderr, "facet: save status=%d\n", (int) aStatus); }
    return aStatus == PCDM_SS_OK;
  }
  catch (const Standard_Failure&)
  {
    return false;
  }
}

bool Document::openDocument (const std::string& thePath)
{
  if (thePath.empty()) { return false; }
  const std::u16string aPath16 = utf8ToUtf16 (thePath);
  occ::handle<TDocStd_Document> aDoc;
  try
  {
    const PCDM_ReaderStatus aStatus = XCAFApp_Application::GetApplication()->Open (TCollection_ExtendedString (aPath16.c_str()), aDoc);
    if (aStatus != PCDM_RS_OK || aDoc.IsNull())
    {
      std::fprintf (stderr, "facet: open status=%d null=%d\n", (int) aStatus, (int) aDoc.IsNull());
      return false;
    }
  }
  catch (const Standard_Failure&)
  {
    return false;
  }

  occ::handle<XCAFApp_Application> anApp = XCAFApp_Application::GetApplication();
  if (!myDoc.IsNull())
    anApp->Close (myDoc);
  myDoc = aDoc;
  myUndoNames.clear();
  myRedoNames.clear();
  invalidateShapeIndex();

  std::string aWhat;
  try { aWhat = std::filesystem::path (thePath).filename().string(); }
  catch (...) {}
  publishLoaded (aWhat.empty() ? std::string ("文档") : aWhat);
  return true;
}

void Document::publishLoaded (const std::string& theWhat)
{
  DocChange anEvent;
  anEvent.kind        = DocEventKind::Loaded;
  anEvent.commandName = theWhat;
  if (!myDoc.IsNull())
  {
    occ::handle<XCAFDoc_ShapeTool> aShapeTool = XCAFDoc_DocumentTool::ShapeTool (myDoc->Main());
    NCollection_Sequence<TDF_Label> aRoots;
    aShapeTool->GetFreeShapes (aRoots);
    TCollection_AsciiString anEntry;
    for (const TDF_Label& aLabel : aRoots)
    {
      TDF_Tool::Entry (aLabel, anEntry);
      anEvent.added.push_back (anEntry.ToCString());
    }
  }
  notify (anEvent);
}

// ---- 命令 ----

bool Document::setName (const std::string& theEntry, const std::string& theNameUtf8)
{
  auto aLabel = labelOf (theEntry);
  if (!aLabel) { return false; }
  return runCommand ("重命名", [aLabel, &theNameUtf8]() -> bool
  {
    const std::u16string aName = utf8ToUtf16 (theNameUtf8);
    TDataStd_Name::Set (*aLabel, TCollection_ExtendedString (aName.c_str()));
    return true;
  });
}

bool Document::setColor (const std::string& theEntry, double theR, double theG, double theB)
{
  auto aLabel = labelOf (theEntry);
  if (!aLabel) { return false; }
  return runCommand ("改颜色", [this, aLabel, theR, theG, theB]() -> bool
  {
    occ::handle<XCAFDoc_ColorTool> aColorTool = XCAFDoc_DocumentTool::ColorTool (myDoc->Main());
    aColorTool->SetColor (*aLabel, Quantity_Color (theR, theG, theB, Quantity_TOC_RGB), XCAFDoc_ColorSurf);
    return true;
  });
}

bool Document::setVisible (const std::string& theEntry, bool theToShow)
{
  auto aLabel = labelOf (theEntry);
  if (!aLabel) { return false; }
  const char* aCommand = theToShow ? "显示" : "隐藏";
  return runCommand (aCommand, [aLabel, theToShow]() -> bool
  {
    TDataStd_Integer::Set (*aLabel, visibilityGuid(), theToShow ? 1 : 0);
    return true;
  });
}

bool Document::runCommand (const char* theName, const std::function<bool()>& theBody)
{
  if (myDoc.IsNull()) { return false; }

  const occ::handle<TDF_Delta> anOldFirst = myDoc->GetUndos().IsEmpty() ? occ::handle<TDF_Delta>() : myDoc->GetUndos().First();
  const occ::handle<TDF_Delta> anOldLast  = myDoc->GetUndos().IsEmpty() ? occ::handle<TDF_Delta>() : myDoc->GetUndos().Last();

  CommandScope aScope (*myDoc, theName);
  if (!theBody())
  {
    aScope.abort();
    return false;
  }
  aScope.commit();

  const occ::handle<TDF_Delta> aNewDelta = gainedDelta (myDoc->GetUndos(), anOldFirst, anOldLast);
  if (aNewDelta.IsNull())
  {
    return true; // 无实际属性变化（如重复设置同值）：没有新事务，不发事件
  }

  myUndoNames.push_back (theName);
  myRedoNames.clear();
  invalidateShapeIndex();

  DocChange anEvent;
  anEvent.kind        = DocEventKind::Committed;
  anEvent.commandName = theName;
  collectChange (aNewDelta, false, anEvent);
  notify (anEvent);
  return true;
}

bool Document::undo()
{
  if (!canUndo()) { return false; }
  const std::string aName = myUndoNames.back();

  const occ::handle<TDF_Delta> anOldFirst = myDoc->GetRedos().IsEmpty() ? occ::handle<TDF_Delta>() : myDoc->GetRedos().First();
  const occ::handle<TDF_Delta> anOldLast  = myDoc->GetRedos().IsEmpty() ? occ::handle<TDF_Delta>() : myDoc->GetRedos().Last();

  if (!myDoc->Undo()) { return false; }

  myUndoNames.pop_back();
  myRedoNames.push_back (aName);
  invalidateShapeIndex();

  // 刚被撤销的事务此刻位于 redo 栈的新增位置；delta 记录的是正向变化，撤销后需反转增删分类
  const occ::handle<TDF_Delta> anUndone = gainedDelta (myDoc->GetRedos(), anOldFirst, anOldLast);
  DocChange anEvent;
  anEvent.kind        = DocEventKind::Undone;
  anEvent.commandName = aName;
  if (!anUndone.IsNull())
    collectChange (anUndone, true, anEvent);
  notify (anEvent);
  return true;
}

bool Document::redo()
{
  if (!canRedo()) { return false; }
  const std::string aName = myRedoNames.back();

  const occ::handle<TDF_Delta> anOldFirst = myDoc->GetUndos().IsEmpty() ? occ::handle<TDF_Delta>() : myDoc->GetUndos().First();
  const occ::handle<TDF_Delta> anOldLast  = myDoc->GetUndos().IsEmpty() ? occ::handle<TDF_Delta>() : myDoc->GetUndos().Last();

  if (!myDoc->Redo()) { return false; }

  myRedoNames.pop_back();
  myUndoNames.push_back (aName);
  invalidateShapeIndex();

  const occ::handle<TDF_Delta> aRedone = gainedDelta (myDoc->GetUndos(), anOldFirst, anOldLast);
  DocChange anEvent;
  anEvent.kind        = DocEventKind::Redone;
  anEvent.commandName = aName;
  if (!aRedone.IsNull())
    collectChange (aRedone, false, anEvent);
  notify (anEvent);
  return true;
}

bool Document::canUndo() const { return !myDoc.IsNull() && !myDoc->GetUndos().IsEmpty(); }
bool Document::canRedo() const { return !myDoc.IsNull() && !myDoc->GetRedos().IsEmpty(); }

std::string Document::undoCommandName() const { return myUndoNames.empty() ? std::string() : myUndoNames.back(); }
std::string Document::redoCommandName() const { return myRedoNames.empty() ? std::string() : myRedoNames.back(); }

// ---- delta → 事件集合 ----

void Document::collectChange (const occ::handle<TDF_Delta>& theDelta, bool theInvert, DocChange& theChange) const
{
  if (theDelta.IsNull()) { return; }
  TCollection_AsciiString anEntryStr;
  for (const occ::handle<TDF_AttributeDelta>& anAttrDelta : theDelta->AttributeDeltas())
  {
    if (anAttrDelta.IsNull() || anAttrDelta->Label().IsNull()) { continue; }
    TDF_Tool::Entry (anAttrDelta->Label(), anEntryStr);
    const std::string anEntry (anEntryStr.ToCString());

    const bool isAdd = !occ::down_cast<TDF_DeltaOnAddition> (anAttrDelta).IsNull();
    const bool isRem = !occ::down_cast<TDF_DeltaOnRemoval>   (anAttrDelta).IsNull();
    if (isAdd)
      (theInvert ? theChange.removed : theChange.added).push_back (anEntry);
    else if (isRem)
      (theInvert ? theChange.added : theChange.removed).push_back (anEntry);
    else
      theChange.modified.push_back (anEntry);

    const char* anAttrName = "?";
    if (!anAttrDelta->Attribute().IsNull())
      anAttrName = anAttrDelta->Attribute()->DynamicType()->Name();
    theChange.attrChanges[anEntry].push_back (anAttrName);
  }

  auto aDedup = [] (std::vector<std::string>& theList)
  {
    std::sort (theList.begin(), theList.end());
    theList.erase (std::unique (theList.begin(), theList.end()), theList.end());
  };
  aDedup (theChange.added);
  aDedup (theChange.modified);
  aDedup (theChange.removed);
}

// ---- 只读查询 ----

std::optional<TDF_Label> Document::labelOf (const std::string& theEntry) const
{
  if (myDoc.IsNull()) { return std::nullopt; }
  TDF_Label aLabel;
  TDF_Tool::Label (myDoc->GetData(), TCollection_AsciiString (theEntry.c_str()), aLabel, false);
  if (aLabel.IsNull()) { return std::nullopt; }
  return aLabel;
}

Document::NodeInfo Document::makeNodeInfo (const TDF_Label& theLabel) const
{
  NodeInfo anInfo;
  TCollection_AsciiString anEntry;
  TDF_Tool::Entry (theLabel, anEntry);
  anInfo.entry = anEntry.ToCString();

  occ::handle<TDataStd_Name> aName;
  if (theLabel.FindAttribute (TDataStd_Name::GetID(), aName) && !aName.IsNull())
  {
    const char16_t* aData = aName->Get().ToExtString();
    if (aData != nullptr)
      anInfo.nameUtf8 = utf16ToUtf8 (aData, static_cast<size_t> (aName->Get().Length()));
  }

  anInfo.isReference = XCAFDoc_ShapeTool::IsReference (theLabel);
  anInfo.isAssembly  = XCAFDoc_ShapeTool::IsAssembly  (theLabel);

  TDF_Label aShapeLabel = theLabel;
  if (anInfo.isReference)
    XCAFDoc_ShapeTool::GetReferredShape (theLabel, aShapeLabel);

  const TopoDS_Shape aShape = XCAFDoc_ShapeTool::GetShape (aShapeLabel);
  if (!aShape.IsNull())
    anInfo.shapeTypeName = TopAbs::ShapeTypeToString (aShape.ShapeType());

  occ::handle<TDataStd_Integer> aVis;
  if (theLabel.FindAttribute (visibilityGuid(), aVis) && !aVis.IsNull())
    anInfo.isVisible = (aVis->Get() != 0);

  // 颜色优先取实例（组件）自身的，其次取被引用零件的
  Quantity_Color aColor;
  if (getShapeColor (theLabel, aColor) || getShapeColor (aShapeLabel, aColor))
  {
    anInfo.hasColor = true;
    aColor.Values (anInfo.color[0], anInfo.color[1], anInfo.color[2], Quantity_TOC_RGB);
  }
  return anInfo;
}

void Document::walkTree (const std::function<void (const NodeInfo&, int, bool)>& thePre) const
{
  if (myDoc.IsNull()) { return; }
  occ::handle<XCAFDoc_ShapeTool> aShapeTool = XCAFDoc_DocumentTool::ShapeTool (myDoc->Main());
  NCollection_Sequence<TDF_Label> aRoots;
  aShapeTool->GetFreeShapes (aRoots);

  std::function<void (const TDF_Label&, int)> aWalk = [&] (const TDF_Label& theLabel, int theDepth)
  {
    NCollection_Sequence<TDF_Label> aComps;
    if (XCAFDoc_ShapeTool::IsAssembly (theLabel))
      aShapeTool->GetComponents (theLabel, aComps, false);
    thePre (makeNodeInfo (theLabel), theDepth, !aComps.IsEmpty());
    for (const TDF_Label& aComp : aComps)
      aWalk (aComp, theDepth + 1);
  };
  for (const TDF_Label& aRoot : aRoots)
    aWalk (aRoot, 0);
}

std::optional<Document::NodeInfo> Document::nodeInfo (const std::string& theEntry) const
{
  auto aLabel = labelOf (theEntry);
  if (!aLabel) { return std::nullopt; }
  return makeNodeInfo (*aLabel);
}

std::string Document::resolveShapeEntry (const TopoDS_Shape& theSubShape) const
{
  if (theSubShape.IsNull()) { return {}; }
  ensureShapeIndex();
  const auto anIter = myShapeIndex.find (theSubShape.TShape().get());
  return anIter != myShapeIndex.end() ? anIter->second : std::string();
}

void Document::ensureShapeIndex() const
{
  if (!myShapeIndexDirty) { return; }
  myShapeIndex.clear();
  if (!myDoc.IsNull())
  {
    occ::handle<XCAFDoc_ShapeTool> aShapeTool = XCAFDoc_DocumentTool::ShapeTool (myDoc->Main());
    NCollection_Sequence<TDF_Label> aLabels;
    aShapeTool->GetShapes (aLabels); // 全部形状 label（含装配/引用/子形状）
    TCollection_AsciiString anEntry;
    for (const TDF_Label& aLabel : aLabels)
    {
      if (XCAFDoc_ShapeTool::IsReference (aLabel) || XCAFDoc_ShapeTool::IsAssembly (aLabel))
        continue; // 索引到具体零件，装配/引用不参与
      const TopoDS_Shape aShape = aShapeTool->GetShape (aLabel);
      if (aShape.IsNull()) { continue; }
      TDF_Tool::Entry (aLabel, anEntry);
      const std::string anEntryStr (anEntry.ToCString());
      myShapeIndex[aShape.TShape().get()] = anEntryStr;
      const TopAbs_ShapeEnum aKinds[3] = { TopAbs_FACE, TopAbs_EDGE, TopAbs_VERTEX };
      for (TopAbs_ShapeEnum aKind : aKinds)
        for (TopExp_Explorer anExp (aShape, aKind); anExp.More(); anExp.Next())
          myShapeIndex[anExp.Current().TShape().get()] = anEntryStr;
    }
  }
  myShapeIndexDirty = false;
}

std::string Document::rootEntryOf (const std::string& theEntry) const
{
  auto aLabel = labelOf (theEntry);
  if (!aLabel) { return {}; }

  // 自由形状（显示根）集合：它们是 ShapeTool 根(0:1:1)的孩子，
  // 沿父链上溯至第一个自由形状即显示根
  if (myDoc.IsNull()) { return {}; }
  occ::handle<XCAFDoc_ShapeTool> aShapeTool = XCAFDoc_DocumentTool::ShapeTool (myDoc->Main());
  NCollection_Sequence<TDF_Label> aFreeShapes;
  aShapeTool->GetFreeShapes (aFreeShapes);

  TCollection_AsciiString anEntry;
  TDF_Label aCur = *aLabel;
  for (;;)
  {
    TDF_Tool::Entry (aCur, anEntry);
    const std::string aCurEntry (anEntry.ToCString());
    for (const TDF_Label& aFree : aFreeShapes)
    {
      if (aFree == aCur)
        return aCurEntry;
    }
    if (aCur.Father().IsNull())
      break;
    aCur = aCur.Father();
  }
  return {};
}

} // namespace facet
