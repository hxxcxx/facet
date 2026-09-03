// facet/core — 文档事件载荷。纯 C++，禁止依赖 Qt。
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

namespace facet {

/// 事件种类。
enum class DocEventKind
{
  Loaded,    ///< 文档被整体装载（STEP 导入 / BinXCAF 打开 / 新建），订阅方应全量重建
  Committed, ///< 一个事务成功提交
  Undone,    ///< 刚撤销一个事务（集合已按撤销方向反转，见下）
  Redone,    ///< 刚重做一个事务
};

/// 一个事务带来的文档变化。
///
/// - entry 为 OCAF 的 "0:1:1" 形式字符串；
/// - Undone 事件的 added/removed 已反转：delta 记录的是正向事务（“加了属性”），
///   撤销施加的是它的逆（“属性被拿掉”），Document 在发布时完成这一变换；
/// - attrChanges 给出 entry → 变化的属性类型名（如 "TDataStd_Name"、"XCAFDoc_Color"），
///   供订阅者精确过滤（例如仅在颜色变化时刷新显示）。
struct DocChange
{
  DocEventKind        kind = DocEventKind::Committed;
  std::string         commandName; ///< 触发事务的命令名（供 undo/redo 菜单展示）
  std::vector<std::string> added;
  std::vector<std::string> modified;
  std::vector<std::string> removed;
  std::unordered_map<std::string, std::vector<std::string>> attrChanges;

  /// entry 是否被本事件触及（三个集合任一包含）。
  bool touches (const std::string& theEntry) const;
};

inline bool DocChange::touches (const std::string& theEntry) const
{
  auto in = [&theEntry] (const std::vector<std::string>& theList)
  {
    for (const auto& anItem : theList) { if (anItem == theEntry) return true; }
    return false;
  };
  return in (added) || in (modified) || in (removed);
}

} // namespace facet
