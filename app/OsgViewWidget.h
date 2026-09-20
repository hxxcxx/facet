// facet/app — OSG 视图窗口：osgViewer::Viewer 经 GraphicsWindowWin32 嵌入 QWidget，
// 渲染循环由 QTimer 以 CONTINUOUS 帧方案驱动；手势语义与 AIS 侧 ViewWidget 保持一致
// （左键轨道旋转 / 中键平移 / 右键+滚轮缩放 / 单击拾取）。
// 相机状态（eye/center/up）单点在本控件：fitAll 经 OsgSceneView::PoseSink 回落于此。
#pragma once

#include <QTimer>
#include <QWidget>

#include <osg/Matrix>
#include <osg/Vec3d>
#include <osg/ref_ptr>
#include <osgViewer/Viewer>

#include "OsgSceneView.h"

class OsgViewWidget final : public QWidget
{
  Q_OBJECT
public:
  explicit OsgViewWidget (OsgSceneView& theScene, QWidget* theParent = nullptr);
  ~OsgViewWidget() override;

protected:
  void showEvent (QShowEvent* theEvent) override;
  void resizeEvent (QResizeEvent* theEvent) override;
  void mousePressEvent (QMouseEvent* theEvent) override;
  void mouseMoveEvent (QMouseEvent* theEvent) override;
  void mouseReleaseEvent (QMouseEvent* theEvent) override;
  void wheelEvent (QWheelEvent* theEvent) override;

private:
  void bindWindow();
  void orbitBy (double theYawRad, double thePitchRad); // 相机轴轨道旋转（同 AIS 侧语义）
  void applyCamera() const;

  OsgSceneView&              myScene;
  osg::ref_ptr<osgViewer::Viewer> myViewer;
  QTimer                     myRenderTimer;   ///< ~60fps frame() 驱动
  WId                        myBoundWinId = 0;

  // 相机状态（Z-up；直接驱动视图矩阵，不用 manipulator）
  osg::Vec3d myEye    { 300.0, -300.0, 220.0 };
  osg::Vec3d myCenter { 0.0, 0.0, 0.0 };
  osg::Vec3d myUp     { 0.0, 0.0, 1.0 };

  QPointF myLastPos;
  bool    myPressed = false;
  bool    myDragged = false;
};
