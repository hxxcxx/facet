// facet/app — 视口原生消息过滤器：在 Win32 消息层处理 WM_SIZE/WM_ERASEBKGND。
#pragma once

#include <QAbstractNativeEventFilter>
#include <functional>

namespace facet {

/// 拖拽缩放时：子 HWND 立即变化，新暴露区会被系统黑刷擦除，而 Qt 的
/// resize 事件时序滞后——叠加造成“拖拽中黑屏”。
/// 本过滤器在 WM_SIZE 到达的第一时间回调（应用尺寸并重绘），
/// 并拦截 WM_ERASEBKGND 阻止黑擦。
class ViewNativeFilter final : public QAbstractNativeEventFilter
{
public:
  std::function<void()> OnNativeResize; ///< WM_SIZE 即时回调
  void*                 Hwnd     = nullptr;  ///< 目标子窗口句柄（不拥有）

  bool nativeEventFilter (const QByteArray& theEventType, void* theMessage, qintptr* theResult) override;
};

} // namespace facet
