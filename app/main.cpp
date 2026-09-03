#include <QApplication>
#include <QCoreApplication>
#include <QDir>

#include "MainWindow.h"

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

  MainWindow aWindow;
  aWindow.show();

  if (argc > 1)
    aWindow.openStepFile (QString::fromLocal8Bit (argv[1]));

  return anApp.exec();
}
