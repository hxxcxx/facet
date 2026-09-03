// facet/app — 文档事件桥：把 core 的 C++ 观察者回调转成 Qt 信号。
#pragma once

#include <QObject>
#include <QMetaType>

#include <facet/Document.h>

/// 订阅 facet::Document，以 Qt 信号形式转发文档事件。
///
/// 生命周期：作为 MainWindow 的普通成员（无 QObject 父对象）声明在
/// Document/OccScene 之后，保证析构顺序为先桥、后场景、后文档——
/// 析构时自动退订。Qt 侧（面板/视图）connect 本类信号即可。
class DocQtBridge final : public QObject, public facet::IDocObserver
{
  Q_OBJECT
public:
  explicit DocQtBridge (facet::Document& theDoc, QObject* theParent = nullptr);
  ~DocQtBridge() override;

  void onDocEvent (const facet::DocChange& theEvent) override;

signals:
  void docEvent (const facet::DocChange& theEvent);

private:
  facet::Document& myDoc;
};

Q_DECLARE_METATYPE (facet::DocChange)
