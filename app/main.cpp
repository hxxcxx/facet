#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QSplitter>

#include "MainWindow.h"
#include "MultiSceneView.h"
#include "OccScene.h"
#include "ViewWidget.h"

#ifdef FACET_HAVE_OSG
  #include "OsgSceneView.h"
  #include "OsgViewWidget.h"
#endif

namespace {

// OCCT 持久化驱动依赖 CSF_* 资源目录（Plugin / XCAF 格式定义）。
// 仅在用户未自行设置时指向 exe 旁的 occt-resources。
void setupOcctResources()
{
  const QString aResDir = QCoreApplication::applicationDirPath() + QStringLiteral ("/occt-resources");
  if (!QDir (aResDir).exists())
    return;
  const QByteArray aUtf8 = QDir::toNativeSeparators (aResDir).toLocal8Bit();
  if (qEnvironmentVariableIsEmpty ("CSF_PluginDefaults"))
    qputenv ("CSF_PluginDefaults", aUtf8);
  if (qEnvironmentVariableIsEmpty ("CSF_XCAFDefaults"))
    qputenv ("CSF_XCAFDefaults", aUtf8);
}

} // namespace

int main (int argc, char* argv[])
{
  QApplication anApp (argc, argv);
  anApp.setApplicationName (QStringLiteral ("facet"));
  anApp.setOrganizationName (QStringLiteral ("facet"));
  setupOcctResources();

  // ---- 组装（唯一认识具体后端的地方）----
  // 栈声明顺序 = 析构反序：窗口先析构（视图控件随布局销毁），组合器/后端次之，文档最后。
  facet::Document aDoc;
  auto aMulti = std::make_unique<MultiSceneView>();
  auto aOccScene = std::make_unique<OccScene> (aDoc);
  auto* aOccWidget = new ViewWidget (*aOccScene); // 所有权交由 MainWindow 布局接管
  aMulti->addBackend (std::move (aOccScene));     // 后端所有权移交组合器

  QWidget* aCentral = aOccWidget; // 传给 MainWindow 的"视图控件"

#ifdef FACET_HAVE_OSG
  // OSG 双后端并存：同一文档广播给两个后端，选择经组合器跨后端传播
  auto aOsgScene = std::make_unique<OsgSceneView> (aDoc);
  auto* aOsgWidget = new OsgViewWidget (*aOsgScene);
  aMulti->addBackend (std::move (aOsgScene));

  auto* aSplit = new QSplitter (Qt::Horizontal);
  aSplit->addWidget (aOccWidget);
  aSplit->addWidget (aOsgWidget);
  aSplit->setStretchFactor (0, 1);
  aSplit->setStretchFactor (1, 1);
  aCentral = aSplit;
#endif

  MainWindow aWindow (aDoc, *aMulti, aCentral);
  aWindow.show();

  if (argc > 1)
    aWindow.openStepFile (QString::fromLocal8Bit (argv[1]));

  return anApp.exec();
}
