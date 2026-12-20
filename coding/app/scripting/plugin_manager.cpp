#include "workspace/workspace.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace pythonoda
{
void Workspace::managePlugins()
{
    QDialog dialog(this);
    dialog.setWindowTitle("Python 插件");
    dialog.resize(840, 360);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel("只加载可信的本地插件。插件与宿主具有相同的文件访问权限。"));
    auto *table = new QTableWidget(0, 5);
    table->setHorizontalHeaderLabels({"名称", "版本", "状态", "命令", "清单路径"});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(table);
    auto fill = [&]
    {
        table->setRowCount(0);
        for (const auto &p : scripts.plugins())
        {
            QStringList names;
            for (const auto &name : p.commands)
                names.append(QString::fromStdString(name));
            const QStringList columns{QString::fromStdWString(p.name), QString::fromStdWString(p.version), p.enabled ? "已启用" : "已停用",
                                      names.join(", "), QString::fromStdWString(p.path)};
            const auto row = table->rowCount();
            table->insertRow(row);
            for (int i = 0; i < columns.size(); ++i)
            {
                auto *cell = new QTableWidgetItem(columns[i]);
                cell->setToolTip(columns[i]);
                table->setItem(row, i, cell);
            }
        }
    };
    fill();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *load = buttons->addButton("加载清单", QDialogButtonBox::ActionRole);
    auto *toggle = buttons->addButton("停用 / 启用", QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto run = [&](const std::string &action, const QString &argument)
    {
        try
        {
            auto output = scripts.manage(action, argument);
            if (!output.isEmpty())
                log(output);
            fill();
        }
        catch (const std::exception &e)
        {
            log(QString::fromUtf8(e.what()));
            QMessageBox::warning(&dialog, "插件操作失败", QString::fromUtf8(e.what()));
        }
    };
    connect(load, &QPushButton::clicked, &dialog,
            [&]
            {
                const auto path = QFileDialog::getOpenFileName(&dialog, "加载可信插件", {}, "插件清单 (plugin.json)");
                if (!path.isEmpty())
                    run("load", path);
            });
    connect(toggle, &QPushButton::clicked, &dialog,
            [&]
            {
                const auto row = table->currentRow();
                if (row < 0)
                    return;
                const auto plugin = scripts.plugins().at(row);
                if (plugin.enabled)
                    run("disable", QString::fromStdWString(plugin.id));
                else
                    run("load", QString::fromStdWString(plugin.path));
                table->selectRow(row);
            });
    dialog.exec();
}

} // namespace pythonoda
