// facet/tests — core 集成测试：STEP 装载、命令事务、事件管线（方向/栈序/反转）、持久化往返、子形状解析。
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include <BRepPrimAPI_MakeBox.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <STEPControl_StepModelType.hxx>
#include <STEPControl_Writer.hxx>
#include <TopAbs.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Shape.hxx>
#include <XCAFDoc_ShapeTool.hxx>

#include <facet/Document.h>

static int theFailedCount = 0;

#define CHECK(theCond, theMsg) \
  do { \
    if (theCond) { std::printf ("[PASS] %s\n", theMsg); } \
    else { ++theFailedCount; std::printf ("[FAIL] %s  (%s:%d)\n", theMsg, __FILE__, __LINE__); } \
  } while (false)

namespace {

struct Recorder final : facet::IDocObserver
{
  std::vector<facet::DocChange> events;
  void onDocEvent (const facet::DocChange& theEvent) override { events.push_back (theEvent); }
  const facet::DocChange* last() const { return events.empty() ? nullptr : &events.back(); }

  static bool contains (const std::vector<std::string>& theList, const std::string& theItem)
  {
    for (const auto& anItem : theList) { if (anItem == theItem) { return true; } }
    return false;
  }
  static bool attrHas (const facet::DocChange& theEvent, const std::string& theEntry, const char* theAttr)
  {
    const auto anIter = theEvent.attrChanges.find (theEntry);
    if (anIter == theEvent.attrChanges.end()) { return false; }
    for (const auto& aName : anIter->second) { if (aName == theAttr) { return true; } }
    return false;
  }
};

} // namespace

int main()
{
  const std::string aStepPath = "facet_sample.step";

  // 1) 生成自包含样例 STEP
  {
    const TopoDS_Shape aBox = BRepPrimAPI_MakeBox (60.0, 40.0, 30.0).Shape();
    STEPControl_Writer aWriter;
    aWriter.Transfer (aBox, STEPControl_StepModelType::STEPControl_AsIs);
    CHECK (aWriter.Write (aStepPath.c_str()) == IFSelect_RetDone, "写出样例 STEP");
  }

  facet::Document aDoc;
  Recorder aRecorder;
  aDoc.addObserver (&aRecorder);

  // 2) STEP 装载
  CHECK (aDoc.loadStep (aStepPath), "loadStep 成功");
  CHECK (aRecorder.last() && aRecorder.last()->kind == facet::DocEventKind::Loaded, "Loaded 事件");
  CHECK (aRecorder.last() && !aRecorder.last()->added.empty(), "Loaded 事件包含顶层 entry");

  std::string aRootEntry;
  std::string aOriginalName;
  int nbNodes = 0;
  aDoc.walkTree ([&] (const facet::Document::NodeInfo& theNode, int /*theDepth*/, bool /*theHasChildren*/)
  {
    if (nbNodes++ == 0) { aRootEntry = theNode.entry; aOriginalName = theNode.nameUtf8; }
  });
  CHECK (!aRootEntry.empty(), "walkTree 有根节点");

  // 3) 重命名（提交 + 事件）
  CHECK (aDoc.setName (aRootEntry, "箱体"), "setName 成功");
  const facet::DocChange* anEvent = aRecorder.last();
  CHECK (anEvent && anEvent->kind == facet::DocEventKind::Committed
        && Recorder::contains (anEvent->modified, aRootEntry), "重命名事件: modified 含根");
  CHECK (anEvent && Recorder::attrHas (*anEvent, aRootEntry, "TDataStd_Name"), "重命名事件属性明细");
  {
    const auto anInfo = aDoc.nodeInfo (aRootEntry);
    CHECK (anInfo && anInfo->nameUtf8 == "箱体", "名称生效（UTF-8 往返）");
  }

  // 4) 改色（提交）
  CHECK (aDoc.setColor (aRootEntry, 0.2, 0.4, 0.6), "setColor 成功");
  {
    const auto anInfo = aDoc.nodeInfo (aRootEntry);
    CHECK (anInfo && anInfo->hasColor, "颜色生效");
  }

  // 5) 撤销：必须先撤销后提交的“改颜色”——验证 delta 取栈与方向反转。
  //    XCAF 颜色实现：ColorTool 在调色板 label 上建 XCAFDoc_Color 定义、
  //    以 TDataStd_TreeNode 关联零件 label，因此事件里 XCAFDoc_Color 出现在
  //    颜色定义 entry 上，零件 entry 上是 TreeNode 变化。
  CHECK (aDoc.undo(), "undo #1");
  anEvent = aRecorder.last();
  CHECK (anEvent && anEvent->kind == facet::DocEventKind::Undone, "Undone 事件");
  {
    bool hasColorAttr = false;
    bool rootNameTouched = false;
    if (anEvent)
      for (const auto& aPair : anEvent->attrChanges)
        for (const auto& aName : aPair.second)
        {
          if (aName == "XCAFDoc_Color") { hasColorAttr = true; }
          if (aPair.first == aRootEntry && aName == "TDataStd_Name") { rootNameTouched = true; }
        }
    CHECK (hasColorAttr, "undo #1 撤销的是改颜色（栈序正确）");
    CHECK (!rootNameTouched, "undo #1 未触及名称");
  }
  {
    const auto anInfo = aDoc.nodeInfo (aRootEntry);
    CHECK (anInfo && !anInfo->hasColor, "撤销后颜色属性回退");
  }

  // 6) 再撤销：名称回到 STEP 原名；栈耗尽
  CHECK (aDoc.undo(), "undo #2");
  {
    const auto anInfo = aDoc.nodeInfo (aRootEntry);
    CHECK (anInfo && anInfo->nameUtf8 == aOriginalName, "撤销后名称回退到原名");
  }
  CHECK (!aDoc.undo(), "撤销栈已空");

  // 7) 重做（LIFO）：先恢复名称，再恢复颜色
  CHECK (aDoc.redo(), "redo #1");
  anEvent = aRecorder.last();
  CHECK (anEvent && anEvent->kind == facet::DocEventKind::Redone, "Redone 事件");
  {
    const auto anInfo = aDoc.nodeInfo (aRootEntry);
    CHECK (anInfo && anInfo->nameUtf8 == "箱体", "重做 #1 恢复名称");
  }
  CHECK (aDoc.redo(), "redo #2");
  {
    const auto anInfo = aDoc.nodeInfo (aRootEntry);
    CHECK (anInfo && anInfo->hasColor, "重做 #2 恢复颜色");
  }

  // 8) 可见性命令 + 撤销
  CHECK (aDoc.setVisible (aRootEntry, false), "隐藏命令");
  {
    const auto anInfo = aDoc.nodeInfo (aRootEntry);
    CHECK (anInfo && !anInfo->isVisible, "隐藏生效");
  }
  CHECK (aDoc.undo(), "撤销隐藏");
  {
    const auto anInfo = aDoc.nodeInfo (aRootEntry);
    CHECK (anInfo && anInfo->isVisible, "撤销隐藏后恢复可见");
  }

  // 9) 持久化往返（BinXCAF；OCCT 按格式追加 .xbf 扩展名）
  const std::string aSavePath = "facet_sample.xbf";
  CHECK (aDoc.saveDocument (aSavePath), "saveDocument 成功");
  {
    facet::Document aDoc2;
    Recorder aRecorder2;
    aDoc2.addObserver (&aRecorder2);
    CHECK (aDoc2.openDocument (aSavePath), "openDocument 成功");
    CHECK (aRecorder2.last() && aRecorder2.last()->kind == facet::DocEventKind::Loaded, "打开产生 Loaded 事件");
    bool hasShape = false;
    aDoc2.walkTree ([&] (const facet::Document::NodeInfo&, int, bool) { hasShape = true; });
    CHECK (hasShape, "往返后仍有形状");
    CHECK (!aDoc2.canUndo(), "新文档撤销栈为空");
  }

  // 10) 子形状 → 零件 entry 解析
  {
    const auto aLabel = aDoc.labelOf (aRootEntry);
    CHECK (aLabel.has_value(), "labelOf 根");
    if (aLabel)
    {
      const TopoDS_Shape aShape = XCAFDoc_ShapeTool::GetShape (*aLabel);
      bool aFaceResolved = false;
      for (TopExp_Explorer anExp (aShape, TopAbs_FACE); anExp.More(); anExp.Next())
      {
        if (!aDoc.resolveShapeEntry (anExp.Current()).empty()) { aFaceResolved = true; break; }
      }
      CHECK (aFaceResolved, "面 → 零件 entry 解析");
    }
    CHECK (aDoc.rootEntryOf (aRootEntry) == aRootEntry, "根的 rootEntryOf 为自身");
  }

  if (theFailedCount == 0) { std::printf ("\n全部通过\n"); }
  else { std::printf ("\n失败 %d 项\n", theFailedCount); }
  return theFailedCount == 0 ? 0 : 1;
}
