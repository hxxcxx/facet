// facet/core — RAII 事务。纯 C++，禁止依赖 Qt。
#pragma once

#include <string>

#include <TDocStd_Document.hxx>

namespace facet {

/// RAII 命令作用域：构造时打开 OCAF 命令，显式 commit() 提交；
/// 未提交而离开作用域（含异常）则整体回滚。
///
/// 语义注意：OCAF 允许嵌套命令，但嵌套会让事务/事件粒度失真，
/// 因此构造时若发现已有打开的命令会先提交旧命令（防御性处理）。
/// 业务代码不直接使用本类，统一经 facet::Document::runCommand。
class CommandScope
{
public:
  CommandScope (TDocStd_Document& theDoc, std::string theName);
  ~CommandScope();

  CommandScope (const CommandScope&) = delete;
  CommandScope& operator= (const CommandScope&) = delete;

  void commit(); ///< 提前提交，析构时不再重复
  void abort();  ///< 显式回滚

private:
  TDocStd_Document& myDoc;
  std::string       myName;
  bool              myOpen;
};

} // namespace facet
