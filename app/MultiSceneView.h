// facet/app — 多后端组合器：把 SceneView 接口广播给所有子渲染后端。
//
// 职责：
// - 命令类接口（fitAll/selectRoots/显示模式/可见性…）遍历所有后端执行；
// - 选择传播：任一后端内发生选择变化时，把选中的 entry 集合同步到其他
//   后端（静默标志抑制回环），再通知 UI；
// - 查询类接口（selectedRootEntries/pickSummary/selectionMode）代理
//   “活跃后端”——最近一次报告选择变化的那个。
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "SceneView.h"

class MultiSceneView final : public SceneView
{
public:
  MultiSceneView() = default;
  ~MultiSceneView() override = default;

  MultiSceneView (const MultiSceneView&) = delete;
  MultiSceneView& operator= (const MultiSceneView&) = delete;

  /// 注册后端（所有权归组合器；后端的选择变化回调由本类接管）。
  void addBackend (std::unique_ptr<SceneView> theBackend);

  // SceneView 接口
  void setSelectionChangedCallback (std::function<void()> theCallback) override;
  void fitAll() override;
  void selectRoots (const std::vector<std::string>& theRootEntries) override;
  std::vector<std::string> selectedRootEntries() const override;
  void setDisplayShaded (bool theShaded) override;
  void setSelectionMode (SelectionMode theMode) override;
  SelectionMode selectionMode() const override;
  PickSummary pickSummary() const override;
  void setVisibilityOfSelected (bool theToShow) override;

private:
  void onBackendSelectionChanged (size_t theBackendIndex);
  SceneView* activeBackend() const;

  std::vector<std::unique_ptr<SceneView>> myBackends;
  SceneView*             myActive = nullptr;  ///< 最近报告选择的后端（查询代理）
  std::function<void()>  myUiCallback;
  bool                   mySyncing = false;   ///< 跨后端选择同步中，抑制回环
};
