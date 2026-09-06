#include <QApplication>
#include <QCoreApplication>
#include <QDir>

#include "MainWindow.h"
#include "OccScene.h"
#include "ViewWidget.h"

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
  // 栈声明顺序 = 析构反序：窗口先析构（视图控件注销观察者），场景次之，文档最后。
  facet::Document aDoc;
  auto aScene = std::make_unique<OccScene> (aDoc);
  auto* aViewWidget = new ViewWidget (*aScene); // 所有权交由 MainWindow 布局接管
  MainWindow aWindow (aDoc, *aScene, aViewWidget);
  aWindow.show();

  if (argc > 1)
    aWindow.openStepFile (QString::fromLocal8Bit (argv[1]));

  return anApp.exec();
}
