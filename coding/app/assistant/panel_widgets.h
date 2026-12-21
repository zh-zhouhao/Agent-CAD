#pragma once
#include <QLabel>
#include <QPushButton>

namespace agentcad::assistant_ui
{
/// 创建适合助手表单展示的可换行文本标签。
/// @param text 标签文字。
inline QLabel *label(const QString &text)
{
    auto *item = new QLabel(text);
    item->setTextFormat(Qt::PlainText);
    item->setWordWrap(true);
    item->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return item;
}

/// 创建带稳定对象名的助手按钮。
/// @param name 用于定位控件的名称。
/// @param title 按钮显示文字。
inline QPushButton *button(const QString &name, const QString &title)
{
    auto *item = new QPushButton(title);
    item->setObjectName("ai." + name);
    return item;
}
} // namespace agentcad::assistant_ui
