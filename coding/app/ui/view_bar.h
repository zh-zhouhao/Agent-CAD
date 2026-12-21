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
    /// 构建画布上的视图模式、显示样式和全图操作栏。
    /// @param parent 承载视图栏的画布。
    /// @param dispatch 向画布转发命令的回调。
    ViewBar(QWidget *parent, const std::function<void(QString)> &dispatch);
    /// 按工作模式、渲染样式及可用宽度更新视图栏。
    /// @param spatial 是否处于三维模式。
    /// @param shaded 是否为实体着色。
    /// @param hidden 是否为消隐模式。
    /// @param filtered 是否有临时隐藏的对象。
    /// @param availableWidth 可用于视图栏的逻辑像素宽度。
    void sync(bool spatial, bool shaded, bool hidden, bool filtered, int availableWidth);

private:
    QToolButton *plan_, *space_, *style_, *fit_, *restore_;
};
} // namespace agentcad::ui
