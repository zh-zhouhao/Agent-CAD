#include "workspace/workspace.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace agentcad
{
// 将交互放在宿主事务之前。用户取消不会执行插件，也不会打断正在输入的绘图命令。
/// 收集插件命令参数，确认后在当前图纸运行该命令。
/// @param name 已注册的插件命令名。
bool Workspace::runPlugin(const QString &name)
{
    QPointer<Canvas> page = current();
    const auto schema = QJsonDocument::fromJson(scripts.manage("command_parameters", name).toUtf8());
    if (!schema.isArray())
        throw std::runtime_error("插件命令参数定义无效");
    const auto rows = schema.array();
    std::string action = "command";
    QString argument = name;
    if (!rows.isEmpty())
    {
        QDialog dialog(this);
        dialog.setObjectName("commandParameters");
        dialog.setAttribute(Qt::WA_DontShowOnScreen, testAttribute(Qt::WA_DontShowOnScreen));
        dialog.setWindowTitle("命令参数   ·   " + name);
        auto *layout = new QVBoxLayout(&dialog);
        auto *title = new QLabel(name + "    ·    目标图纸    " + page->title);
        title->setTextFormat(Qt::PlainText);
        layout->addWidget(title);
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        auto *fields = new QWidget;
        scroll->setWidget(fields);
        auto *form = new QFormLayout(fields);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        layout->addWidget(scroll, 1);
        QList<QLineEdit *> inputs;
        for (const auto &item : rows)
        {
            const auto row = item.toObject();
            auto *edit = new QLineEdit(QString::number(row["value"].toDouble(), 'g', QLocale::FloatingPointShortest));
            edit->setObjectName("parameter." + row["key"].toString());
            auto *label = new QLabel(row["label"].toString());
            label->setTextFormat(Qt::PlainText);
            label->setBuddy(edit);
            form->addRow(label, edit);
            inputs.append(edit);
        }
        auto *warning = new QLabel;
        warning->setTextFormat(Qt::PlainText);
        warning->setStyleSheet("color:#ff999f;");
        layout->addWidget(warning);
        for (auto *edit : inputs)
            connect(edit, &QLineEdit::textChanged, warning, &QLabel::clear);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText("执行命令");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog,
                // 逐项校验插件参数，全部有效时才接受参数对话框。
                [&]
                {
                    QJsonObject values;
                    for (int i = 0; i < inputs.size(); ++i)
                    {
                        const auto row = rows.at(i).toObject();
                        try
                        {
                            const auto value = input::number(inputs.at(i)->text());
                            if (row["positive"].toBool() && value <= 0)
                                throw std::invalid_argument("必须大于零");
                            values.insert(row["key"].toString(), value);
                        }
                        catch (const std::exception &error)
                        {
                            warning->setText(row["label"].toString() + "   " + QString::fromUtf8(error.what()));
                            inputs.at(i)->setFocus();
                            inputs.at(i)->selectAll();
                            return;
                        }
                    }
                    const QJsonObject request{{"name", name}, {"values", values}};
                    argument = QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact));
                    action = "parameterized_command";
                    dialog.accept();
                });
        dialog.resize(392, qMin(528, 154 + rows.size() * 42));
        inputs.first()->setFocus();
        inputs.first()->selectAll();
        if (dialog.exec() != QDialog::Accepted)
            return false;
    }
    if (!page || page != current())
        throw std::logic_error("目标图纸已变化，请重新调用命令");
    page->cancelPreview();
    const auto output = scripts.execute(*page, action, argument);
    if (!output.isEmpty())
        log(output);
    return true;
}
} // namespace agentcad
