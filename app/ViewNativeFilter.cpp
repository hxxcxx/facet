#include "ViewNativeFilter.h"

#include <QByteArray>

// 本翻译单元在包含任何 OCCT 头之前引入 windows.h，避免宏/前向声明干扰
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace facet {

bool ViewNativeFilter::nativeEventFilter (const QByteArray& theEventType, void* theMessage, qintptr* theResult)
{
  if (theEventType != "windows_generic_MSG")
    return false;
  if (Hwnd == nullptr || !OnNativeResize)
    return false;

  const MSG* aMsg = static_cast<const MSG*> (theMessage);
  if (static_cast<void*> (aMsg->hwnd) != Hwnd)
    return false;

  if (aMsg->message == WM_ERASEBKGND)
  {
    if (theResult != nullptr) { *theResult = 1; } // 已擦：GL 全区绘制，无需系统背景填充
    return true;
  }
  if (aMsg->message == WM_SIZE)
    OnNativeResize(); // 原生时序同步处理，不等 Qt 事件循环
  return false;
}

} // namespace facet
