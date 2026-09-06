// facet/app — 主窗口：组合根（拥有 Document/OccScene/事件桥）+ 工具栏 + 装配树 + 属性面板。
#pragma once

#include <memory>
#include <string>

#include <QMainWindow>

#include "DocQtBridge.h"
#include "SceneView.h"

class QTreeWidget;
class QTreeWidgetItem;
class QLineEdit;
class QCheckBox;
class QPushButton;
class QLabel;
class QComboBox;
class QAction;
class ViewWidget;

/// 组合根：只认识 Document + SceneView 接口 + 视图控件（QWidget*）。
/// 具体后端（OccScene/ViewWidget）由 main.cpp 组装并注入，MainWindow
/// 不维护任何渲染后端类型——新增 OSG 等后端时本类零改动。
class MainWindow final : public QMainWindow
{
  Q_OBJECT
public:
  /// @param theViewWidget  后端创建的视图控件（所有权交由本窗口的布局接管）
  MainWindow (facet::Document& theDoc, SceneView& theScene, QWidget* theViewWidget);
  ~MainWindow() override;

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

  // ---- 注入的依赖（引用成员；生命周期由 main.cpp 组装顺序保证）----
  facet::Document& myDoc;
  SceneView&       myScene;      ///< 渲染后端接口
  QWidget*         myViewWidget = nullptr; ///< 后端视图控件（centralWidget 接管）
  DocQtBridge      myBridge;

  // ---- UI（Qt 父子结构管理生命周期）----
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
