#include <facet/CommandScope.h>

namespace facet {

CommandScope::CommandScope (TDocStd_Document& theDoc, std::string theName)
: myDoc (theDoc),
  myName (std::move (theName)),
  myOpen (true)
{
  if (myDoc.HasOpenCommand())
    myDoc.CommitCommand();
  myDoc.OpenCommand();
}

CommandScope::~CommandScope()
{
  if (myOpen)
    myDoc.AbortCommand(); // 未提交即离开作用域（含异常路径）：回滚
}

void CommandScope::commit()
{
  if (myOpen)
  {
    myDoc.CommitCommand();
    myOpen = false;
  }
}

void CommandScope::abort()
{
  if (myOpen)
  {
    myDoc.AbortCommand();
    myOpen = false;
  }
}

} // namespace facet
