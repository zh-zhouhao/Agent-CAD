#pragma once
#include <QLabel>
#include <QPushButton>

namespace pythonoda::assistant_ui
{
inline QLabel *label(const QString &text)
{
    auto *item = new QLabel(text);
    item->setTextFormat(Qt::PlainText);
    item->setWordWrap(true);
    item->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return item;
}

inline QPushButton *button(const QString &name, const QString &title)
{
    auto *item = new QPushButton(title);
    item->setObjectName("ai." + name);
    return item;
}
} // namespace pythonoda::assistant_ui
