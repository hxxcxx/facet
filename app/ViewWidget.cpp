#include "ViewWidget.h"

#include <QCoreApplication>
#include <QMouseEvent>
#include <QWheelEvent>

#include <AIS_SelectionScheme.hxx>
#include <NCollection_Vec2.hxx>
#include <Quantity_Color.hxx>
#include <WNT_Window.hxx>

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

  myNativeFilter = std::make_unique<facet::ViewNativeFilter>();
  myNativeFilter->OnNativeResize = [this] { onNativeResized(); };
  QCoreApplication::instance()->installNativeEventFilter (myNativeFilter.get());

  myView = myScene.viewer()->CreateView();
  myView->SetBackgroundColor (Quantity_Color (0.12, 0.13, 0.16, Quantity_TOC_RGB));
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
  if (!myView.IsNull())
  {
    myView->FitAll();
    myView->ZFitAll();
  }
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

  if (theEvent->button() == Qt::LeftButton)
    myView->StartRotation (devX (myLastPos.x()), devY (myLastPos.y()));
}

void ViewWidget::mouseMoveEvent (QMouseEvent* theEvent)
{
  const QPointF aPos = theEvent->position();

  if (myPressed)
  {
    if ((aPos - myLastPos).manhattanLength() > 3)
      myDragged = true;
    if (theEvent->buttons() & Qt::LeftButton)
      myView->Rotation (devX (aPos.x()), devY (aPos.y()));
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

  // 单击（非拖拽）→ 拾取：先 MoveTo 检测（与 hover 同一拾取路径，已验证可靠），
  // 再 SelectDetected 提交选择。
  // 注：不用 SelectRectangle(单点,单点)——实测该矩形拾取路径命中率不稳定。
  const int aX = devX (theEvent->position().x());
  const int aY = devY (theEvent->position().y());
  const AIS_SelectionScheme aScheme = (theEvent->modifiers() & Qt::CTRL)
                                    ? AIS_SelectionScheme_Add
                                    : AIS_SelectionScheme_Replace;
  myScene.context()->MoveTo (aX, aY, myView, false);
  myScene.context()->SelectDetected (aScheme);
  myView->Redraw(); // 选择后显式重绘，否则持久高亮不上屏
  emit selectionChanged();
}

void ViewWidget::wheelEvent (QWheelEvent* theEvent)
{
  const double aCoef = (theEvent->angleDelta().y() > 0) ? 0.9 : 1.0 / 0.9;
  myView->SetZoom (aCoef, true);
}
