// facet/core — 文档观察者接口。纯 C++，禁止依赖 Qt。
#pragma once

namespace facet {

struct DocChange;

/// 文档事件订阅者。实现方约定：
/// - 回调在提交线程上同步执行（当前即 GUI 线程）；
/// - 回调内只读：禁止修改文档（避免重入事务/通知风暴），写操作只走 facet::Document 命令；
/// - 析构前必须从 Document 退订（观察者是裸指针，文档不管理其生命周期）。
class IDocObserver
{
public:
  virtual ~IDocObserver() = default;
  virtual void onDocEvent (const DocChange& theEvent) = 0;
};

} // namespace facet
