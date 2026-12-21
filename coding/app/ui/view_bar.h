#pragma once
#include <QFrame>
#include <functional>

class QToolButton;

namespace agentcad::ui
{
// 仅发出宿主命令。每个画布持有自己的控件，切换文档时无需迁移按钮状态。
class ViewBar final : public QFrame
{
public:
    ViewBar(QWidget *parent, const std::function<void(QString)> &dispatch);
    void sync(bool spatial, bool shaded, bool hidden, int availableWidth);

private:
    QToolButton *plan_, *space_, *style_, *fit_;
};
} // namespace agentcad::ui
