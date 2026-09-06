// facet/app — 3D 视图窗口：原生窗口句柄交给 WNT_Window，OCCT 独占绘制。
// 手势由 Qt 事件直接驱动 V3d_View 公开接口（不使用 AIS_ViewController）：
//   左键拖动=旋转   中键拖动=平移   右键拖动=缩放   滚轮=缩放
//   左键单击=选择（Ctrl=加选）
#pragma once

#include <QTimer>
#include <QWidget>

#include <memory>

#include <Aspect_Window.hxx>
#include <Aspect_TypeOfResize.hxx>
#include <WNT_Window.hxx>
#include <V3d_View.hxx>

#include "OccScene.h"

namespace facet { class ViewNativeFilter; }

/// 重写 DoResize 的 WNT_Window：按视图层喂入的物理像素矩形应用尺寸。
///
/// 原因：基类 DoResize() 用 GetWindowPlacement 无条件覆盖窗口矩形，
/// 对 Qt 的子窗口该查询返回过时值（高 DPI 下停在构造时的小尺寸），
/// 导致 GL 视口与实际客户区不符（画面缩在左下角）。
class ViewWindow final : public WNT_Window
{
public:
  explicit ViewWindow (const Aspect_Handle theHandle)
  : WNT_Window (theHandle) {}

  void SetPhysicalSize (const int theW, const int theH)
  {
    myW = theW;
    myH = theH;
  }

  //! 应用喂入尺寸，并按基类的 mask→枚举语义报告变化边
  Aspect_TypeOfResize DoResize() override
  {
    if (IsVirtual())
      return WNT_Window::DoResize();

    const int anOldW = myLastW;
    const int anOldH = myLastH;
    SetPos (0, 0, myW, myH);
    myLastW = myW;
    myLastH = myH;

    const bool isW = (myW != anOldW);
    const bool isH = (myH != anOldH);
    if (isW && isH) { return Aspect_TOR_RIGHT_AND_BOTTOM_BORDER; }
    if (isW)        { return Aspect_TOR_RIGHT_BORDER; }
    if (isH)        { return Aspect_TOR_BOTTOM_BORDER; }
    return Aspect_TOR_NO_BORDER;
  }

private:
  int myW = 0, myH = 0;
  int myLastW = 0, myLastH = 0;
};

class ViewWidget final : public QWidget
{
  Q_OBJECT
public:
  explicit ViewWidget (OccScene& theScene, QWidget* theParent = nullptr);
  ~ViewWidget() override;

  void fitAll();
  occ::handle<V3d_View> view() const { return myView; }

  /// 原生 WM_SIZE 到达时的即时处理（由原生事件过滤器调用）。
  void onNativeResized();

  /// 锁定 Z 轴向上的轨道旋转（标准 CAD 手感）：
  /// theYawRad 绕世界竖直轴、thePitchRad 绕屏幕水平轴，模型永不歪斜。
  void orbitBy (double theYawRad, double thePitchRad);

signals:
  void selectionChanged(); // 单击选择/加选后发出，UI 面板据此刷新

protected:
  void paintEvent (QPaintEvent* theEvent) override;
  void resizeEvent (QResizeEvent* theEvent) override;
  void showEvent (QShowEvent* theEvent) override;
  void changeEvent (QEvent* theEvent) override;
  void mousePressEvent (QMouseEvent* theEvent) override;
  void mouseMoveEvent (QMouseEvent* theEvent) override;
  void mouseReleaseEvent (QMouseEvent* theEvent) override;
  void wheelEvent (QWheelEvent* theEvent) override;
  bool event (QEvent* theEvent) override; // WinIdChange / DPI 变化时重绑窗口

private:
  void bindWindow();
  void applyPhysicalSize();  // 按物理像素显式喂给 OCCT 窗口并触发放缩
  void rebuildSurface();     // resize 落定后重建 GL 表面（自愈兜底）

  // 逻辑坐标 → 视图设备像素（Y 翻转：OCCT 原点在左下，Qt 在左上）
  int devX (double theLogicalX) const;
  int devY (double theLogicalY) const;

  OccScene&                   myScene;
  occ::handle<V3d_View>       myView;
  occ::handle<Aspect_Window>  myWindow;
  QTimer                      myResizeSettle;   ///< resize 防抖，落定后重建表面
  QTimer                      myCubeAnimTimer;  ///< ViewCube 转向动画步进（~60fps）
  std::unique_ptr<facet::ViewNativeFilter> myNativeFilter; ///< 原生消息层尺寸/擦除处理
  WId                         myBoundWinId = 0;
  QPointF                     myLastPos;     // 逻辑坐标
  bool                        myPressed = false;
  bool                        myDragged  = false;
};
