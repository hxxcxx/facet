#include "MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <optional>

// 注意：本文件面向 SceneView 接口编程，不 include 任何渲染后端头。

namespace {
constexpr int kTreeEntryRole = Qt::UserRole;
}

MainWindow::~MainWindow() = default;

MainWindow::MainWindow (facet::Document& theDoc, SceneView& theScene, QWidget* theViewWidget)
: QMainWindow (nullptr),
  myDoc (theDoc),
  myScene (theScene),
  myViewWidget (theViewWidget),
  myBridge (theDoc)
{
  setWindowTitle (QStringLiteral ("facet — STEP 查看器"));
  resize (1280, 800);
  buildUi();
  myScene.setSelectionChangedCallback ([this] { onSelectionChanged(); });
  connect (&myBridge, &DocQtBridge::docEvent, this, &MainWindow::onDocEvent);
  refreshUndoRedoActions();
}

// ---- UI 组装 ----

void MainWindow::buildUi()
{
  setCentralWidget (myViewWidget); // 后端视图控件（所有权由布局接管）

  // 工具栏
  QToolBar* aBar = addToolBar (QStringLiteral ("主工具栏"));
  aBar->setMovable (false);

  QAction* anOpenAct = aBar->addAction (QStringLiteral ("打开 STEP…"));
  connect (anOpenAct, &QAction::triggered, this, &MainWindow::onOpenStep);

  QAction* aSaveAct = aBar->addAction (QStringLiteral ("保存文档"));
  connect (aSaveAct, &QAction::triggered, this, &MainWindow::onSaveDocument);

  QAction* anOpenDocAct = aBar->addAction (QStringLiteral ("打开文档…"));
  connect (anOpenDocAct, &QAction::triggered, this, &MainWindow::onOpenDocument);

  aBar->addSeparator();
  myUndoAct = aBar->addAction (QStringLiteral ("撤销"), [this] { myDoc.undo(); });
  myRedoAct = aBar->addAction (QStringLiteral ("重做"), [this] { myDoc.redo(); });

  aBar->addSeparator();
  auto* aDispBox = new QComboBox (aBar);
  aDispBox->addItems ({ QStringLiteral ("着色"), QStringLiteral ("线框") });
  connect (aDispBox, &QComboBox::currentIndexChanged, this, [this] (int theIndex)
  {
    myScene.setDisplayShaded (theIndex == 0);
  });
  aBar->addWidget (aDispBox);

  mySelModeBox = new QComboBox (aBar);
  mySelModeBox->addItems ({ QStringLiteral ("选择: 零件"), QStringLiteral ("选择: 面"), QStringLiteral ("选择: 边") });
  connect (mySelModeBox, &QComboBox::currentIndexChanged, this, [this] (int theIndex)
  {
    myScene.setSelectionMode (theIndex == 0 ? SelectionMode::Part
                             : theIndex == 1 ? SelectionMode::Face
                                             : SelectionMode::Edge);
    refreshSelectionUi();
  });
  aBar->addWidget (mySelModeBox);

  aBar->addSeparator();
  QAction* aHideAct = aBar->addAction (QStringLiteral ("隐藏选中"), [this] { myScene.setVisibilityOfSelected (false); });
  QAction* aShowAct = aBar->addAction (QStringLiteral ("显示选中"), [this] { myScene.setVisibilityOfSelected (true); });
  aHideAct->setToolTip (QStringLiteral ("提交一条可撤销的隐藏命令"));
  aShowAct->setToolTip (QStringLiteral ("提交一条可撤销的显示命令"));

  QAction* aFitAct = aBar->addAction (QStringLiteral ("适配视图"), [this] { myScene.fitAll(); });

  // 左侧：装配树
  auto* aTreeDock = new QDockWidget (QStringLiteral ("装配结构"), this);
  aTreeDock->setAllowedAreas (Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
  myTree = new QTreeWidget (aTreeDock);
  myTree->setHeaderLabels ({ QStringLiteral ("名称"), QStringLiteral ("类型") });
  myTree->setColumnWidth (0, 220);
  aTreeDock->setWidget (myTree);
  addDockWidget (Qt::LeftDockWidgetArea, aTreeDock);
  connect (myTree, &QTreeWidget::currentItemChanged, this, [this] { onTreeCurrentChanged(); });

  // 右侧：属性面板
  auto* aPropDock = new QDockWidget (QStringLiteral ("属性"), this);
  aPropDock->setAllowedAreas (Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
  auto* aPanel = new QWidget (aPropDock);
  auto* aForm = new QFormLayout (aPanel);
  myNameEdit = new QLineEdit (aPanel);
  myColorBtn = new QPushButton (QStringLiteral ("颜色…"), aPanel);
  myVisBox   = new QCheckBox (QStringLiteral ("可见"), aPanel);
  myInfoLabel = new QLabel (aPanel);
  myInfoLabel->setWordWrap (true);
  aForm->addRow (QStringLiteral ("名称"), myNameEdit);
  aForm->addRow (QStringLiteral ("外观"), myColorBtn);
  aForm->addRow (QStringLiteral ("状态"), myVisBox);
  aForm->addRow (QStringLiteral ("信息"), myInfoLabel);
  aPropDock->setWidget (aPanel);
  addDockWidget (Qt::RightDockWidgetArea, aPropDock);

  connect (myNameEdit, &QLineEdit::editingFinished, this, &MainWindow::onNameEdited);
  connect (myColorBtn, &QPushButton::clicked, this, &MainWindow::onColorClicked);
  connect (myVisBox, &QCheckBox::toggled, this, &MainWindow::onVisibilityToggled);

  (void) aFitAct;
  statusBar()->showMessage (QStringLiteral ("就绪"));
}

// ---- 文件 ----

void MainWindow::openStepFile (const QString& thePath)
{
  if (thePath.isEmpty()) { return; }
  QApplication::setOverrideCursor (Qt::WaitCursor);
  const bool isOk = myDoc.loadStep (thePath.toStdString());
  QApplication::restoreOverrideCursor();
  if (!isOk)
  {
    QMessageBox::warning (this, QStringLiteral ("facet"),
                          QStringLiteral ("STEP 文件加载失败：\n%1").arg (thePath));
    return;
  }
  myScene.fitAll();
}

void MainWindow::onOpenStep()
{
  const QString aPath = QFileDialog::getOpenFileName (this, QStringLiteral ("打开 STEP"),
                                                      QString(),
                                                      QStringLiteral ("STEP (*.step *.stp);;所有文件 (*)"));
  openStepFile (aPath);
}

void MainWindow::onSaveDocument()
{
  const QString aPath = QFileDialog::getSaveFileName (this, QStringLiteral ("保存文档"),
                                                      QString(),
                                                      QStringLiteral ("facet 文档 (*.xbf)"));
  if (aPath.isEmpty()) { return; }
  QString aFile = aPath;
  if (!aFile.endsWith (QStringLiteral (".xbf"), Qt::CaseInsensitive))
    aFile += QStringLiteral (".xbf");
  if (!myDoc.saveDocument (aFile.toStdString()))
    QMessageBox::warning (this, QStringLiteral ("facet"), QStringLiteral ("文档保存失败。"));
  else
    statusBar()->showMessage (QStringLiteral ("已保存 %1").arg (aFile), 5000);
}

void MainWindow::onOpenDocument()
{
  const QString aPath = QFileDialog::getOpenFileName (this, QStringLiteral ("打开文档"),
                                                      QString(),
                                                      QStringLiteral ("facet 文档 (*.xbf)"));
  if (aPath.isEmpty()) { return; }
  QApplication::setOverrideCursor (Qt::WaitCursor);
  const bool isOk = myDoc.openDocument (aPath.toStdString());
  QApplication::restoreOverrideCursor();
  if (isOk)
    myScene.fitAll();
  else
    QMessageBox::warning (this, QStringLiteral ("facet"), QStringLiteral ("文档打开失败。"));
}

// ---- 事件 ----

void MainWindow::onDocEvent (const facet::DocChange& theEvent)
{
  refreshUndoRedoActions();
  if (theEvent.kind == facet::DocEventKind::Loaded)
  {
    myCurrentEntry.clear();
    rebuildTree();
    refreshPropertyPanel();
    int aRootCount = static_cast<int> (theEvent.added.size());
    statusBar()->showMessage (QStringLiteral ("已加载 %1（%2 个顶层）")
                                .arg (QString::fromStdString (theEvent.commandName))
                                .arg (aRootCount));
    return;
  }
  // 提交/撤销/重做：树与面板全量刷新（演示规模下成本可忽略；
  // 大文档可改为按 added/removed/modified 精确增删树节点）
  rebuildTree();
  refreshSelectionUi();
}

void MainWindow::refreshUndoRedoActions()
{
  const bool canUndo = myDoc.canUndo();
  myUndoAct->setEnabled (canUndo);
  myUndoAct->setText (canUndo
    ? QStringLiteral ("撤销: %1").arg (QString::fromStdString (myDoc.undoCommandName()))
    : QStringLiteral ("撤销"));

  const bool canRedo = myDoc.canRedo();
  myRedoAct->setEnabled (canRedo);
  myRedoAct->setText (canRedo
    ? QStringLiteral ("重做: %1").arg (QString::fromStdString (myDoc.redoCommandName()))
    : QStringLiteral ("重做"));
}

// ---- 装配树 ----

void MainWindow::rebuildTree()
{
  mySyncingTree = true;
  myTree->clear();
  std::vector<QTreeWidgetItem*> aParents (16, nullptr);
  myDoc.walkTree ([&] (const facet::Document::NodeInfo& theNode, int theDepth, bool /*theHasChildren*/)
  {
    QTreeWidgetItem* aParent = (theDepth == 0) ? myTree->invisibleRootItem()
                                               : (theDepth < static_cast<int> (aParents.size()) ? aParents[theDepth - 1] : nullptr);
    auto* anItem = new QTreeWidgetItem (aParent);
    QString aName = QString::fromStdString (theNode.nameUtf8);
    if (aName.isEmpty())
      aName = QStringLiteral ("(未命名)");
    anItem->setText (0, aName);
    QString aType = QString::fromStdString (theNode.shapeTypeName);
    if (theNode.isReference) { aType += QStringLiteral (" ·实例"); }
    if (theNode.isAssembly)  { aType += QStringLiteral (" ·装配"); }
    anItem->setText (1, aType);
    anItem->setData (0, kTreeEntryRole, QString::fromStdString (theNode.entry));
    anItem->setToolTip (0, QString::fromStdString (theNode.entry));
    if (!theNode.isVisible)
    {
      anItem->setForeground (0, QBrush (QColor (128, 128, 128)));
      anItem->setText (0, aName + QStringLiteral ("（隐藏）"));
    }
    if (theDepth < static_cast<int> (aParents.size()))
      aParents[theDepth] = anItem;
  });
  myTree->expandAll();
  mySyncingTree = false;
}

void MainWindow::syncTreeToEntry (const std::string& theEntry)
{
  if (mySyncingTree) { return; }
  mySyncingTree = true;
  const QString aTarget = QString::fromStdString (theEntry);
  for (QTreeWidgetItemIterator anIter (myTree); *anIter; ++anIter)
  {
    if ((*anIter)->data (0, kTreeEntryRole).toString() == aTarget)
    {
      myTree->setCurrentItem (*anIter);
      break;
    }
  }
  mySyncingTree = false;
}

void MainWindow::onTreeCurrentChanged()
{
  if (mySyncingTree) { return; }
  QTreeWidgetItem* anItem = myTree->currentItem();
  const std::string anEntry = anItem ? anItem->data (0, kTreeEntryRole).toString().toStdString() : std::string();
  myCurrentEntry = anEntry;
  if (!anEntry.empty())
  {
    const std::string aRoot = myDoc.rootEntryOf (anEntry);
    if (!aRoot.empty())
      myScene.selectRoots ({ aRoot });
  }
  refreshPropertyPanel();
}

// ---- 选择与属性面板 ----

void MainWindow::onSelectionChanged()
{
  refreshSelectionUi();
}

void MainWindow::refreshSelectionUi()
{
  const std::vector<std::string> aRoots = myScene.selectedRootEntries();
  if (!aRoots.empty())
  {
    myCurrentEntry = aRoots.front();
    syncTreeToEntry (myCurrentEntry);
  }
  refreshPropertyPanel();
}

void MainWindow::refreshPropertyPanel()
{
  std::optional<facet::Document::NodeInfo> anInfoOpt;
  if (!myCurrentEntry.empty())
    anInfoOpt = myDoc.nodeInfo (myCurrentEntry);
  const bool hasTarget = anInfoOpt.has_value();

  myNameEdit->setEnabled (hasTarget);
  myColorBtn->setEnabled (hasTarget);
  myVisBox->setEnabled (hasTarget);
  myNameEdit->setReadOnly (!hasTarget);

  QString anInfoText;
  if (hasTarget)
  {
    const auto& anInfo = *anInfoOpt;
    if (!myNameEdit->hasFocus())
      myNameEdit->setText (QString::fromStdString (anInfo.nameUtf8));

    if (anInfo.hasColor)
      myCurrentColor = QColor::fromRgbF (anInfo.color[0], anInfo.color[1], anInfo.color[2]);
    myColorBtn->setStyleSheet (QStringLiteral ("background-color: %1;").arg (myCurrentColor.name()));

    myVisBox->blockSignals (true);
    myVisBox->setChecked (anInfo.isVisible);
    myVisBox->blockSignals (false);

    anInfoText = QStringLiteral ("标签: %1\n类型: %2")
                   .arg (QString::fromStdString (anInfo.entry))
                   .arg (QString::fromStdString (anInfo.shapeTypeName));
  }
  else
  {
    myInfoLabel->clear();
    myNameEdit->clear();
    return;
  }

  // 面/边选择模式：补充子形状摘要
  const PickSummary aPick = myScene.pickSummary();
  if (!aPick.subShapeKind.empty())
  {
    anInfoText += QStringLiteral ("\n选中子形状: %1").arg (QString::fromStdString (aPick.subShapeKind));
    if (!aPick.partNameUtf8.empty())
      anInfoText += QStringLiteral ("\n所属零件: %1").arg (QString::fromStdString (aPick.partNameUtf8));
  }
  myInfoLabel->setText (anInfoText);
}

void MainWindow::onNameEdited()
{
  if (myCurrentEntry.empty()) { return; }
  const std::string aName = myNameEdit->text().toStdString();
  myDoc.setName (myCurrentEntry, aName); // 面板经事件回流刷新
}

void MainWindow::onColorClicked()
{
  if (myCurrentEntry.empty()) { return; }
  const QColor aColor = QColorDialog::getColor (myCurrentColor, this, QStringLiteral ("设置颜色"));
  if (!aColor.isValid()) { return; }
  myCurrentColor = aColor;
  myColorBtn->setStyleSheet (QStringLiteral ("background-color: %1;").arg (aColor.name()));
  myDoc.setColor (myCurrentEntry, aColor.redF(), aColor.greenF(), aColor.blueF());
}

void MainWindow::onVisibilityToggled (bool theOn)
{
  if (myCurrentEntry.empty()) { return; }
  // 可见性按显示根生效（v1 语义：XCAFPrs_AISObject 以整棵子树为交互对象）
  const std::string aRoot = myDoc.rootEntryOf (myCurrentEntry);
  const std::string aTarget = aRoot.empty() ? myCurrentEntry : aRoot;
  myDoc.setVisible (aTarget, theOn);
}
