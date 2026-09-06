#include "ViewWidget.h"

#include <QCoreApplication>
#include <QMouseEvent>
#include <QWheelEvent>

#include <AIS_SelectionScheme.hxx>
#include <AIS_ViewCube.hxx>
#include <Graphic3d_Camera.hxx>
#include <NCollection_Vec2.hxx>
#include <Quantity_Color.hxx>
#include <SelectMgr_EntityOwner.hxx>
#include <V3d_TypeOfOrientation.hxx>
#include <WNT_Window.hxx>

#include <cmath>

#include <gp_Ax1.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include "ViewNativeFilter.h"

ViewWidget::ViewWidget (OccScene& theScene, QWidget* theParent)
: QWidget (theParent),
  myScene (theScene)
{
  // OCCT 直接绘制到原生表面，Qt 不做背景清理
  setAttribute (Qt::WA_PaintOnScreen);
  setAttribute (Qt::WA_NoSystemBackground);
  setAttribute (Qt::WA_OpaquePaintEvent);
  setMouseTracking (true);              // 悬停高亮需要 move 事件
  setContextMenuPolicy (Qt::PreventContextMenu); // 右键用于缩放拖拽
  setMinimumSize (QSize (64, 48));      // 最小占位即可；过大导致小窗口下布局溢出、部件被隐藏

  myResizeSettle.setSingleShot (true);
  myResizeSettle.setInterval (150);
  connect (&myResizeSettle, &QTimer::timeout, this, [this] { rebuildSurface(); });

  myCubeAnimTimer.setInterval (16); // ~60fps
  connect (&myCubeAnimTimer, &QTimer::timeout, this, [this]
  {
    if (!myScene.stepViewCubeAnimation())
      myCubeAnimTimer.stop();
  });

  myNativeFilter = std::make_unique<facet::ViewNativeFilter>();
  myNativeFilter->OnNativeResize = [this] { onNativeResized(); };
  QCoreApplication::instance()->installNativeEventFilter (myNativeFilter.get());

  myView = myScene.viewer()->CreateView();
  myView->SetBackgroundColor (Quantity_Color (0.12, 0.13, 0.16, Quantity_TOC_RGB));
  myScene.registerView (myView); // 场景跟踪视图（fitAll 多视图操作 + ViewCube 动画绑定）
  bindWindow();
}

ViewWidget::~ViewWidget()
{
  QCoreApplication::instance()->removeNativeEventFilter (myNativeFilter.get());
}

void ViewWidget::onNativeResized()
{
  applyPhysicalSize(); // WM_SIZE 原生时序：立即按新尺寸重绘
}

void ViewWidget::bindWindow()
{
  const WId anId = winId();
  if (anId == 0)
    return;
  if (myBoundWinId == anId && !myWindow.IsNull())
    return;
  myBoundWinId = anId;
  myNativeFilter->Hwnd = reinterpret_cast<void*> (static_cast<intptr_t> (anId)); // 跟随当前绑定的 HWND

  // HWND 交给 OCCT；尺寸由 applyPhysicalSize 按物理像素喂入
  myWindow = new ViewWindow (reinterpret_cast<Aspect_Handle> (static_cast<intptr_t> (anId)));
  myView->SetWindow (myWindow);
  applyPhysicalSize();
  if (isVisible())
    myView->Redraw();
}

// WNT_Window 基类的 DoResize 用 GetWindowPlacement 覆盖尺寸，对 Qt 子窗口
// 不可靠（高 DPI 下停在构造时的小尺寸，画面缩在左下角）；ViewWindow 重写后
// 按此处喂入的物理像素应用。
void ViewWidget::applyPhysicalSize()
{
  if (myView.IsNull() || myWindow.IsNull())
    return;
  const occ::handle<ViewWindow> aWin = occ::down_cast<ViewWindow> (myWindow);
  if (aWin.IsNull())
    return;
  const int aW = static_cast<int> (width()  * devicePixelRatioF());
  const int aH = static_cast<int> (height() * devicePixelRatioF());
  if (aW < 2 || aH < 2)
    return; // 布局瞬时 0 尺寸：喂给 GL 会损坏表面
  aWin->SetPhysicalSize (aW, aH);
  myView->MustBeResized();
  if (isVisible())
    myView->Redraw();
}

// resize 结束后的兜底：强制重建 GL 表面。
// 窗口缩放过程中（布局瞬时极小尺寸等）表面可能损坏，事后重绘也无法恢复；
// SetWindow 走 OCCT 的表面重建路径，配合重设尺寸实现自愈。
void ViewWidget::rebuildSurface()
{
  if (myView.IsNull() || myWindow.IsNull() || !isVisible())
    return;
  myView->SetWindow (myWindow);
  applyPhysicalSize();
}

int ViewWidget::devX (double theLogicalX) const
{
  return static_cast<int> (theLogicalX * devicePixelRatioF());
}

int ViewWidget::devY (double theLogicalY) const
{
  return static_cast<int> ((height() - theLogicalY) * devicePixelRatioF());
}

void ViewWidget::fitAll()
{
  myScene.fitAll(); // 场景层统一实现（多视图遍历 FitAll+ZFitAll）
}

// ---- Qt 事件 ----

void ViewWidget::paintEvent (QPaintEvent* /*theEvent*/)
{
  if (!myView.IsNull())
    myView->Redraw();
}

void ViewWidget::resizeEvent (QResizeEvent* /*theEvent*/)
{
  applyPhysicalSize();
  myResizeSettle.start(); // 防抖：布局稳定后重建 GL 表面兜底
}

void ViewWidget::showEvent (QShowEvent* /*theEvent*/)
{
  bindWindow();
  // 首次显示/从最小化恢复：原生表面内容无效，重设尺寸并主动绘制
  if (!myView.IsNull())
  {
    applyPhysicalSize();
    myView->Redraw();
  }
}

void ViewWidget::changeEvent (QEvent* theEvent)
{
  // 最大化/还原/恢复：Qt 不一定派发 resize，原生表面内容也已失效；
  // 不主动处理的话，要等下一次交互（如滚轮触发 SetZoom 的重绘）画面才回来
  if (theEvent->type() == QEvent::WindowStateChange && !myView.IsNull() && !isMinimized())
  {
    applyPhysicalSize();
    myView->Redraw();
  }
  QWidget::changeEvent (theEvent);
}

bool ViewWidget::event (QEvent* theEvent)
{
  if (theEvent->type() == QEvent::WinIdChange)
  {
    myBoundWinId = 0;  // 强制重绑
    bindWindow();
  }
  else if (theEvent->type() == QEvent::DevicePixelRatioChange)
  {
    applyPhysicalSize(); // 跨屏/缩放变化时按新 DPR 重设物理尺寸
    if (isVisible() && !myView.IsNull())
      myView->Redraw();
  }
  return QWidget::event (theEvent);
}

void ViewWidget::mousePressEvent (QMouseEvent* theEvent)
{
  myLastPos = theEvent->position();
  myPressed = true;
  myDragged = false;
}

void ViewWidget::orbitBy (double theYawRad, double thePitchRad)
{
  const occ::handle<Graphic3d_Camera> aCam = myView->Camera();
  const gp_Pnt aCenter = aCam->Center();
  gp_Pnt anEye = aCam->Eye();
  gp_Dir anUp  = aCam->Up();

  // 水平拖 → 绕相机 up 轴（当前视角的竖直轴）。
  // 不绕世界 Z：俯视/仰视时视线与 Z 平行会退化为原地自旋（锁死）。
  if (theYawRad != 0.0)
  {
    gp_Trsf aRot;
    aRot.SetRotation (gp_Ax1 (aCenter, anUp), theYawRad);
    anEye.Transform (aRot);
  }

  // 垂直拖 → 绕相机右向量（屏幕水平轴）俯仰。
  // 两轴都与当前视角绑定且互不产生滚转分量：任意姿态有效，地平线不歪。
  if (thePitchRad != 0.0)
  {
    gp_Vec aFwd (anEye, aCenter);          // 视线方向
    gp_Vec aRight = aFwd.Crossed (anUp);   // 相机右向量
    if (aRight.Magnitude() > 1e-6)         // 俯仰至视线与 up 共线时退化为零，跳过
    {
      gp_Trsf aRot;
      aRot.SetRotation (gp_Ax1 (aCenter, gp_Dir (aRight)), thePitchRad);
      anEye.Transform (aRot);
      anUp.Transform (aRot);
    }
  }

  aCam->SetEye (anEye);
  aCam->SetUp (anUp);
  myView->Redraw();
}

void ViewWidget::mouseMoveEvent (QMouseEvent* theEvent)
{
  const QPointF aPos = theEvent->position();

  if (myPressed)
  {
    if ((aPos - myLastPos).manhattanLength() > 3)
      myDragged = true;
    if (theEvent->buttons() & Qt::LeftButton)
    {
      // 锁定 Z 轴向上的轨道旋转：拖满视口宽/高 ≈ 180°。
      // 取反号是主流 CAD 约定：往右拖模型朝右转、往下拖模型顶部朝用户倾倒
      const double aYaw   = -(aPos.x() - myLastPos.x()) * M_PI / qMax (width(), 1);
      const double aPitch = -(aPos.y() - myLastPos.y()) * M_PI / qMax (height(), 1);
      orbitBy (aYaw, aPitch);
    }
    else if (theEvent->buttons() & Qt::MiddleButton)
      myView->Pan (static_cast<int> ((aPos.x() - myLastPos.x()) * devicePixelRatioF()),
                   static_cast<int> ((myLastPos.y() - aPos.y()) * devicePixelRatioF()));
    else if (theEvent->buttons() & Qt::RightButton)
      myView->Zoom (devX (myLastPos.x()), devY (myLastPos.y()),
                    devX (aPos.x()),        devY (aPos.y()));
  }
  else
  {
    // 悬停：动态高亮
    myScene.context()->MoveTo (devX (aPos.x()), devY (aPos.y()), myView, true);
  }
  myLastPos = aPos;
}

void ViewWidget::mouseReleaseEvent (QMouseEvent* theEvent)
{
  const bool wasDrag = myDragged;
  myPressed = false;
  myDragged = false;
  if (theEvent->button() != Qt::LeftButton || wasDrag)
    return;

  const int aX = devX (theEvent->position().x());
  const int aY = devY (theEvent->position().y());

  // ViewCube 屏幕空间拾取：OCCT 的 MoveTo 对 TriedronPers 对象在本窗口配置下
  // 检测不到（实测 hover/click 均无响应），故自行按已知的锚定位置命中。
  // cube 锚定右下角 offset (100,100)（与 OccScene 中一致），size 70。
  // 注意 aX/aY 是 OCCT 坐标（原点左下，Y 向上）。
  {
    int aVpW = 0, aVpH = 0;
    myView->Window()->Size (aVpW, aVpH);
    // TriedronPers RIGHT_LOWER + offset(100,100)：cube 中心在距右边/底边各 100 像素处
    // （OCCT 视口坐标原点在左下，故中心 y = 100 而非 H-100）
    const int aCubeCx = aVpW - 100;
    const int aCubeCy = 100;
    const int aDx = aX - aCubeCx;
    const int aDy = aY - aCubeCy;
    if (aDx * aDx + aDy * aDy <= 60 * 60)
    {
      // 按相对方位选最近的主轴面（场景约定 +Z-up；aDy>0 即屏幕上方）
      V3d_TypeOfOrientation anOrient;
      if (std::abs (aDy) > std::abs (aDx) * 1.4)
        anOrient = (aDy > 0) ? V3d_TypeOfOrientation_Zup_Top : V3d_TypeOfOrientation_Zup_Bottom;
      else if (std::abs (aDx) > std::abs (aDy) * 1.4)
        anOrient = (aDx > 0) ? V3d_TypeOfOrientation_Zup_Right : V3d_TypeOfOrientation_Zup_Left;
      else
        anOrient = (aDy > 0) ? V3d_TypeOfOrientation_Zup_Front : V3d_TypeOfOrientation_Zup_Back;
      if (myScene.startViewCubeAnimation (new AIS_ViewCubeOwner (myScene.viewCube(), anOrient)))
        myCubeAnimTimer.start();
      return;
    }
  }

  // 模型拾取：先 MoveTo 检测（与 hover 同一拾取路径，已验证可靠）。
  const AIS_SelectionScheme aScheme = (theEvent->modifiers() & Qt::CTRL)
                                    ? AIS_SelectionScheme_Add
                                    : AIS_SelectionScheme_Replace;
  myScene.context()->MoveTo (aX, aY, myView, false);
  myScene.context()->SelectDetected (aScheme);
  myView->Redraw(); // 选择后显式重绘，否则持久高亮不上屏
  myScene.notifySelectionChanged(); // 通知 UI 刷新选中联动（纯 C++ 回调）
}

void ViewWidget::wheelEvent (QWheelEvent* theEvent)
{
  // 主流约定：向上滚 = 放大（拉近）；SetZoom 系数 >1 为放大
  const double aCoef = (theEvent->angleDelta().y() > 0) ? 1.0 / 0.9 : 0.9;
  myView->SetZoom (aCoef, true);
}
