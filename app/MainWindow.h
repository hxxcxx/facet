// facet/app — 主窗口：组合根（拥有 Document/OccScene/事件桥）+ 工具栏 + 装配树 + 属性面板。
#pragma once

#include <memory>
#include <string>

#include <QMainWindow>

#include "DocQtBridge.h"
#include "OccScene.h"

class QTreeWidget;
class QTreeWidgetItem;
class QLineEdit;
class QCheckBox;
class QPushButton;
class QLabel;
class QComboBox;
class QAction;
class ViewWidget;

class MainWindow final : public QMainWindow
{
  Q_OBJECT
public:
  explicit MainWindow (QWidget* theParent = nullptr);

  /// 打开 STEP（供命令行参数/启动调用；同步装载，完成后自适应视图）。
  void openStepFile (const QString& thePath);

private slots:
  void onDocEvent (const facet::DocChange& theEvent);
  void onSelectionChanged();              // 3D 视图点选后
  void onTreeCurrentChanged();            // 装配树点击后
  void onNameEdited();
  void onColorClicked();
  void onVisibilityToggled (bool theOn);
  void onOpenStep();
  void onSaveDocument();
  void onOpenDocument();

private:
  void buildUi();
  void rebuildTree();
  void refreshUndoRedoActions();
  void refreshPropertyPanel();
  void refreshSelectionUi();              // 视图选择 → 树/面板同步
  void syncTreeToEntry (const std::string& theEntry);

  // ---- 组合根：成员声明顺序即依赖顺序，析构反序（桥 → 场景 → 文档）----
  facet::Document        myDoc;
  std::unique_ptr<OccScene> myScene;
  DocQtBridge            myBridge;

  // ---- UI（Qt 父子结构管理生命周期）----
  ViewWidget*  myView      = nullptr;
  QTreeWidget* myTree      = nullptr;
  QLineEdit*   myNameEdit  = nullptr;
  QPushButton* myColorBtn  = nullptr;
  QCheckBox*   myVisBox    = nullptr;
  QLabel*      myInfoLabel = nullptr;
  QComboBox*   mySelModeBox = nullptr;
  QAction*     myUndoAct   = nullptr;
  QAction*     myRedoAct   = nullptr;

  std::string myCurrentEntry;  ///< 属性面板当前目标 label entry
  QColor      myCurrentColor { 200, 200, 200 };
  bool        mySyncingTree  = false;
};
