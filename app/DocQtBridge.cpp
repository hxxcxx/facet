#include "DocQtBridge.h"

DocQtBridge::DocQtBridge (facet::Document& theDoc, QObject* theParent)
: QObject (theParent),
  myDoc (theDoc)
{
  qRegisterMetaType<facet::DocChange> ("facet::DocChange");
  myDoc.addObserver (this);
}

DocQtBridge::~DocQtBridge()
{
  myDoc.removeObserver (this);
}

void DocQtBridge::onDocEvent (const facet::DocChange& theEvent)
{
  // 无条件队列投递：同线程近似直发且保持 FIFO；
  // 将来文档装载移到工作线程时，事件自动被 marshal 回 GUI 线程。
  QMetaObject::invokeMethod (this, [this, theEvent] { emit docEvent (theEvent); }, Qt::QueuedConnection);
}
