// Windows/OSG 的 Win32 图形窗口头必须先于 Qt 头解析（Qt 头链会干扰
// windows.h 的宏环境，导致 OSG 头内 WNDPROC 等类型解析失败）
#include <windows.h>
#include <osgViewer/api/Win32/GraphicsWindowWin32>

#include "OsgViewWidget.h"

#include <QMouseEvent>
#include <QWheelEvent>

#include <osg/Camera>
#include <osgViewer/Viewer>

OsgViewWidget::OsgViewWidget (OsgSceneView& theScene, QWidget* theParent)
: QWidget (theParent),
  myScene (theScene)
{
  setAttribute (Qt::WA_PaintOnScreen);
  setAttribute (Qt::WA_NoSystemBackground);
  setAttribute (Qt::WA_OpaquePaintEvent);
  setMouseTracking (true);
  setContextMenuPolicy (Qt::PreventContextMenu);
  setMinimumSize (QSize (64, 48));

  myViewer = new osgViewer::Viewer();
  myViewer->setSceneData (myScene.sceneRoot());
  // QTimer 驱动连续渲染：手势/fitAll 只改相机矩阵，不主动 requestRedraw，
  // ON_DEMAND 会停在旧帧（fitAll 改矩阵不触发重绘请求），必须 CONTINUOUS
  myViewer->setRunFrameScheme (osgViewer::ViewerBase::CONTINUOUS);
  myViewer->setThreadingModel (osgViewer::ViewerBase::SingleThreaded);
  myViewer->getCamera()->setClearColor (osg::Vec4 (0.12f, 0.13f, 0.16f, 1.0f));
  myScene.registerViewer (myViewer.get());
  // fitAll 的姿态经 sink 落地：相机状态（含手势）单点在本控件
  myScene.setPoseSink ([this] (const osg::Vec3d& theEye, const osg::Vec3d& theCenter, const osg::Vec3d& theUp)
  {
    myEye = theEye;
    myCenter = theCenter;
    myUp = theUp;
    applyCamera();
  });

  connect (&myRenderTimer, &QTimer::timeout, this, [this]
  {
    if (myViewer.valid() && myViewer->isRealized())
      myViewer->frame();
  });
  myRenderTimer.start (16);
  // GL 上下文延迟到 showEvent 绑定：构造期 HWND 尺寸是布局前的占位值，
  // 且过早 realize 会与其它 GL 上下文在像素格式上打架（启动期 #2000 告警）
}

void OsgViewWidget::showEvent (QShowEvent* /*theEvent*/)
{
  if (myBoundWinId != 0)
    return;
  // OCCT 渲染后会把它的 GL 上下文留在 GUI 线程上；OSG GraphicsWindowWin32
  // 选像素格式时会把"之前的上下文"恢复到本窗口的 DC 上——外来上下文与
  // 本窗口像素格式不匹配，必然报 #2000（无效的像素格式）。
  // 先释放线程当前上下文即可：各后端渲染时都会重新绑定（OCCT 的
  // MakeCurrent 每次无条件执行，不缓存 current 状态）。
  if (wglGetCurrentContext() != nullptr)
    wglMakeCurrent (nullptr, nullptr);
  bindWindow();
}

OsgViewWidget::~OsgViewWidget() = default;

void OsgViewWidget::bindWindow()
{
  const WId anId = winId();
  if (anId == 0)
    return;
  if (myBoundWinId == anId && myViewer->isRealized())
    return;
  myBoundWinId = anId;

  // Windows 嵌入：HWND 经 WindowData 建 GraphicsWindowWin32（尺寸按物理像素）
  const int aW = qMax (static_cast<int> (width()  * devicePixelRatioF()), 8);
  const int aH = qMax (static_cast<int> (height() * devicePixelRatioF()), 8);
  osg::ref_ptr<osg::GraphicsContext::Traits> aTraits = new osg::GraphicsContext::Traits();
  aTraits->x = 0;
  aTraits->y = 0;
  aTraits->width  = aW;
  aTraits->height = aH;
  aTraits->windowDecoration = false;
  aTraits->doubleBuffer = true;
  aTraits->inheritedWindowData = new osgViewer::GraphicsWindowWin32::WindowData (
    reinterpret_cast<HWND> (static_cast<intptr_t> (anId)));
  osg::ref_ptr<osg::GraphicsContext> aGc = osg::GraphicsContext::createGraphicsContext (aTraits.get());
  osg::Camera* aCamera = myViewer->getCamera();
  aCamera->setGraphicsContext (aGc.get());
  aCamera->setViewport (new osg::Viewport (0, 0, aW, aH));
  aCamera->setProjectionMatrixAsPerspective (30.0, double (aW) / double (aH), 1.0, 100000.0);
  myViewer->realize();
  applyCamera();
}

void OsgViewWidget::applyCamera() const
{
  if (!myViewer.valid())
    return;
  myViewer->getCamera()->setViewMatrixAsLookAt (myEye, myCenter, myUp);
  myScene.updateHeadlight (myEye, myCenter); // 光照跟随相机（头灯）
}

// ---- 手势（语义与 AIS 侧 ViewWidget 一致） ----

void OsgViewWidget::orbitBy (double theYawRad, double thePitchRad)
{
  const osg::Vec3d anUp (myUp);
  const osg::Vec3d aFwd (myEye - myCenter);
  osg::Vec3d aRight = aFwd ^ anUp; // 叉积 = 相机右向量

  // 水平拖 → 绕 up 轴偏航；垂直拖 → 绕右轴俯仰（任意姿态有效，地平线不歪）
  osg::Matrix aRot = osg::Matrix::rotate (theYawRad, anUp);
  if (aRight.length() > 1e-9)
  {
    aRight.normalize();
    aRot = aRot * osg::Matrix::rotate (thePitchRad, aRight);
  }
  myEye = myCenter + (aFwd * aRot);
  applyCamera();
}

// 渲染帧统一由 myRenderTimer 驱动（CONTINUOUS），paintEvent 不再触发 frame()，
// 避免与定时器双路径渲染同一 viewer。

void OsgViewWidget::resizeEvent (QResizeEvent* /*theEvent*/)
{
  if (!myViewer.valid() || !myViewer->isRealized())
    return;
  const int aW = qMax (static_cast<int> (width()  * devicePixelRatioF()), 8);
  const int aH = qMax (static_cast<int> (height() * devicePixelRatioF()), 8);
  if (osg::GraphicsContext* aGc = myViewer->getCamera()->getGraphicsContext())
  {
    aGc->resized (0, 0, aW, aH);
    osg::Camera* aCamera = myViewer->getCamera();
    aCamera->setViewport (new osg::Viewport (0, 0, aW, aH));
    aCamera->setProjectionMatrixAsPerspective (30.0, double (aW) / double (aH), 1.0, 100000.0);
    applyCamera();
  }
}

void OsgViewWidget::mousePressEvent (QMouseEvent* theEvent)
{
  myLastPos = theEvent->position();
  myPressed = true;
  myDragged = false;
}

void OsgViewWidget::mouseMoveEvent (QMouseEvent* theEvent)
{
  const QPointF aPos = theEvent->position();
  if (myPressed)
  {
    if ((aPos - myLastPos).manhattanLength() > 3)
      myDragged = true;
    if (theEvent->buttons() & Qt::LeftButton)
    {
      // 与 AIS 侧一致：右拖模型右转 / 下拖顶部朝人
      const double aYaw   = -(aPos.x() - myLastPos.x()) * M_PI / qMax (width(), 1);
      const double aPitch = -(aPos.y() - myLastPos.y()) * M_PI / qMax (height(), 1);
      orbitBy (aYaw, aPitch);
    }
    else if (theEvent->buttons() & Qt::MiddleButton)
    {
      // 平移：沿相机右/上向量移动观察中心，步长随距离缩放
      const double aStep = (myEye - myCenter).length() / qMax (height(), 1);
      osg::Vec3d aFwd (myEye - myCenter);
      osg::Vec3d aRight = (aFwd ^ myUp);
      if (aRight.length() > 1e-9) { aRight.normalize(); }
      myCenter += aRight * ( (aPos.x() - myLastPos.x()) * aStep)
                + myUp     * (-(aPos.y() - myLastPos.y()) * aStep);
      myEye += aRight * ( (aPos.x() - myLastPos.x()) * aStep)
             + myUp     * (-(aPos.y() - myLastPos.y()) * aStep);
      applyCamera();
    }
    else if (theEvent->buttons() & Qt::RightButton)
    {
      // 右键拖动缩放：垂直位移改变距离（向上拖拉近）
      const double aFactor = 1.0 + (aPos.y() - myLastPos.y()) / qMax (height(), 1);
      myEye = myCenter + (myEye - myCenter) * aFactor;
      applyCamera();
    }
  }
  myLastPos = aPos;
}

void OsgViewWidget::mouseReleaseEvent (QMouseEvent* theEvent)
{
  const bool wasDrag = myDragged;
  myPressed = false;
  myDragged = false;
  if (theEvent->button() != Qt::LeftButton || wasDrag || !myViewer.valid())
    return;

  // 单击拾取（OSG 窗口坐标原点在左下）
  const int aX = static_cast<int> (theEvent->position().x() * devicePixelRatioF());
  const int aY = static_cast<int> ((height() - theEvent->position().y()) * devicePixelRatioF());
  const bool anAdditive = (theEvent->modifiers() & Qt::CTRL) != 0;
  myScene.pickAt (myViewer.get(), aX, aY, anAdditive);
}

void OsgViewWidget::wheelEvent (QWheelEvent* theEvent)
{
  // 主流约定：向上滚 = 放大（拉近）
  const double aCoef = (theEvent->angleDelta().y() > 0) ? 0.9 : 1.0 / 0.9;
  myEye = myCenter + (myEye - myCenter) * aCoef;
  applyCamera();
}
