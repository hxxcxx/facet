// facet/app — 渲染后端窄接口：以领域语义（entry/选择/显示模式）为词汇，
// 不暴露任何渲染框架类型（AIS/OSG/...）。
//
// 实现方约定：
// - 实现 facet::IDocObserver 订阅文档事件并自行同步场景；
// - 选择粒度、显示模式等枚举以本头文件为准。
#pragma once

#include <functional>
#include <string>
#include <vector>

enum class SelectionMode
{
  Part, ///< 整体（label 级）
  Face, ///< 面
  Edge  ///< 边
};

/// 点选摘要（供属性面板/状态栏，后端无关）。
struct PickSummary
{
  std::string rootEntry;     ///< 显示根 entry（可能为空）
  std::string partNameUtf8;  ///< 面/边模式下子形状所属零件名（可空）
  std::string subShapeKind;  ///< "Face"/"Edge"（整体模式为空）
};

class SceneView
{
public:
  virtual ~SceneView() = default;

  /// 注册"视图内选择变化"回调（UI 层刷新选中联动；纯 C++ 回调，不跨 Qt 信号）。
  virtual void setSelectionChangedCallback (std::function<void()> theCallback) = 0;

  virtual void fitAll() = 0;

  /// 树面板点击 → 同步后端选中（显示根 entry 集合）。
  virtual void selectRoots (const std::vector<std::string>& theRootEntries) = 0;

  /// 当前选中的显示根 entry（去重）。
  virtual std::vector<std::string> selectedRootEntries() const = 0;

  virtual void setDisplayShaded (bool theShaded) = 0;
  virtual void setSelectionMode (SelectionMode theMode) = 0;
  virtual SelectionMode selectionMode() const = 0;

  /// 点选摘要（后端自行决定如何从拾取结果提炼）。
  virtual PickSummary pickSummary() const = 0;

  /// 对当前选中的显示根提交显示/隐藏命令（经文档事件回流生效）。
  virtual void setVisibilityOfSelected (bool theToShow) = 0;
};
