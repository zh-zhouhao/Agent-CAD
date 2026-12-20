#include "drawing/canvas.h"
#include "ui/icons.h"
#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <pythonoda/commands/drafting.h>

namespace pythonoda
{
namespace
{
class Form : public QDialog
{
public:
    Form(Canvas *canvas, QString title, QString action) : QDialog(canvas)
    {
        setWindowTitle(title);
        setMinimumWidth(360);
        layout = new QVBoxLayout(this);
        form = new QFormLayout;
        layout->addLayout(form);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText(action);
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    }

    QDoubleSpinBox *number(QString title, double value, double min = -1e9, double max = 1e9)
    {
        auto *field = new QDoubleSpinBox;
        field->setDecimals(6);
        field->setRange(min, max);
        field->setValue(value);
        form->addRow(title, field);
        return field;
    }

    QSpinBox *count(QString title, int n)
    {
        auto *field = new QSpinBox;
        field->setRange(1, 10001);
        field->setValue(n);
        form->addRow(title, field);
        return field;
    }

    QVBoxLayout *layout;
    QFormLayout *form;
};
} // namespace

bool Canvas::draftingDialog(const QString &token)
{
    const auto &ids = session.selection();
    if (token == "TEXT" || token == "TEXTEDIT")
    {
        cancelPreview();
        const bool edit = token == "TEXTEDIT";
        TextLabel t{{}, L"", 3.5};
        if (edit)
        {
            if (ids.size() != 1 || !std::holds_alternative<TextLabel>(session.model().entities.at(*ids.begin()).geometry))
                throw std::invalid_argument("请选择一条单行文字");
            t = std::get<TextLabel>(session.model().entities.at(*ids.begin()).geometry);
        }
        if (t.content.size() > 255)
            throw std::invalid_argument("文字超过 255 个字符，已保留原文");
        Form form(this, edit ? "编辑单行文字" : "单行文字", edit ? "应用" : "指定插入点");
        form.setObjectName("textForm");
        auto *content = new QLineEdit(QString::fromStdWString(t.content));
        content->setMaxLength(255);
        content->setObjectName("textContent");
        content->setPlaceholderText("输入标记或说明");
        form.form->addRow("文字内容", content);
        auto *h = form.number("字高", t.height, 0.000001);
        auto *r = form.number("旋转角（°）", t.rotation * 180 / pi);
        const double initialHeight = h->value(), initialRotation = r->value();
        if (!form.exec())
            return true;
        if (content->text().trimmed().isEmpty())
            throw std::invalid_argument("文字内容不能为空");
        t.content = content->text().toStdWString();
        // 仅更改正文时保留图中原始精度，避免数值框的显示舍入改变几何。
        if (h->value() != initialHeight)
            t.height = h->value();
        if (r->value() != initialRotation)
            t.rotation = r->value() * pi / 180;
        if (edit)
        {
            session.apply({oda::SetText{*ids.begin(), t.content, t.height, t.rotation}});
            finishEdit();
        }
        else
        {
            label_ = t;
            activate(Tool::Text);
        }
    }
    else if (token == "ARRAY" || token == "ARRAYRECT" || token == "ARRAYPOLAR")
    {
        cancelPreview();
        if (ids.empty())
            throw std::invalid_argument("请先选择阵列对象");
        if (token == "ARRAYPOLAR")
        {
            Form form(this, "环形阵列", "指定阵列中心");
            form.setObjectName("polarForm");
            auto *n = form.count("项目数（含原件）", 6);
            n->setMinimum(2);
            auto *angle = form.number("填充角（°）", 360, -360, 360);
            form.form->addRow(new QLabel("正角逆时针，负角顺时针。副本随阵列旋转。"));
            if (!form.exec())
                return true;
            polarCount_ = n->value();
            polarDegrees_ = angle->value();
            drafting::polar({ids.begin(), ids.end()}, {}, polarCount_, polarDegrees_);
            activate(Tool::Polar);
        }
        else
        {
            Form form(this, "矩形阵列", "创建阵列");
            form.setObjectName("arrayForm");
            auto *rows = form.count("行数", 2), *cols = form.count("列数", 3);
            auto *dx = form.number("列间距 X", 20), *dy = form.number("行间距 Y", 20);
            auto *hint = new QLabel;
            form.form->addRow(hint);
            auto updateCount = [&]
            {
                hint->setText(QString("计入原件，将新增 %1 个对象。可用负间距反向排列。")
                                  .arg((qint64(rows->value()) * cols->value() - 1) * qint64(ids.size())));
            };
            for (auto *field : {rows, cols})
                connect(field, QOverload<int>::of(&QSpinBox::valueChanged), &form, updateCount);
            updateCount();
            if (!form.exec())
                return true;
            session.apply(drafting::rectangular({ids.begin(), ids.end()}, rows->value(), cols->value(), dx->value(), dy->value()));
            finishEdit();
        }
    }
    else if (token == "BLOCK")
    {
        cancelPreview();
        if (ids.empty())
            throw std::invalid_argument("请先选择要定义为块的曲线或文字");
        bool ok = false;
        auto name = QInputDialog::getText(this, "创建块定义", QString("块名（保留选中的 %1 个源对象）").arg(ids.size()), QLineEdit::Normal, {}, &ok)
                        .trimmed();
        if (!ok)
            return true;
        if (name.isEmpty())
            throw std::invalid_argument("请输入块名");
        insert_.name = name.toStdWString();
        activate(Tool::Block);
    }
    else if (token == "INSERT" || token == "BLOCKS")
    {
        cancelPreview();
        blockManager();
    }
    else
        return false;
    return true;
}

void Canvas::blockManager()
{
    QDialog dialog(this);
    dialog.setWindowTitle("块管理");
    dialog.setObjectName("blockManager");
    dialog.setMinimumSize(490, 430);
    auto *layout = new QVBoxLayout(&dialog);
    auto *filter = new QLineEdit;
    filter->setPlaceholderText("查找本地图块");
    filter->setClearButtonEnabled(true);
    filter->setObjectName("blockSearch");
    filter->addAction(ui::icon(ui::Glyph::Search), QLineEdit::LeadingPosition)->setEnabled(false);
    layout->addWidget(filter);
    auto *list = new QTableWidget(0, 3);
    list->setObjectName("blockList");
    list->setHorizontalHeaderLabels({"块名", "模型参照数", "类型"});
    list->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    list->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    list->verticalHeader()->hide();
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setSelectionBehavior(QAbstractItemView::SelectRows);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setShowGrid(false);
    list->setAlternatingRowColors(true);
    auto *empty = new QLabel;
    empty->setAlignment(Qt::AlignCenter);
    auto *stack = new QStackedWidget;
    stack->addWidget(list);
    stack->addWidget(empty);
    layout->addWidget(stack, 1);
    auto *buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    auto button = [&](const char *label)
    {
        auto *b = new QPushButton(label);
        buttons->addWidget(b);
        return b;
    };
    auto *create = button("从选集创建…"), *rename = button("重命名…"), *erase = button("删除未使用块");
    create->setEnabled(!session.selection().empty());
    auto *fields = new QFormLayout;
    layout->addLayout(fields);
    auto *scale = new QDoubleSpinBox;
    scale->setDecimals(6);
    scale->setRange(.000001, 1e9);
    scale->setValue(1);
    fields->addRow("统一比例", scale);
    auto *angle = new QDoubleSpinBox;
    angle->setDecimals(4);
    angle->setRange(-360, 360);
    fields->addRow("旋转角（°）", angle);
    auto *insert = new QPushButton("在图中指定插入点");
    insert->setObjectName("insertBlock");
    insert->setDefault(true);
    layout->addWidget(insert);
    auto selected = [&]
    {
        auto *item = list->item(list->currentRow(), 0);
        return item ? item->text() : QString();
    };
    auto sync = [&]
    {
        auto it = session.model().blocks.find(selected().toStdWString());
        const bool exists = it != session.model().blocks.end();
        rename->setEnabled(exists);
        erase->setEnabled(exists && !it->second.references);
        insert->setEnabled(exists && !it->second.attributes);
    };
    auto refreshList = [&](const QString &preferred)
    {
        list->setRowCount(0);
        int row = 0;
        for (const auto &[key, b] : session.model().blocks)
        {
            auto name = QString::fromStdWString(key);
            if (!name.contains(filter->text().trimmed(), Qt::CaseInsensitive))
                continue;
            const int n = list->rowCount();
            list->insertRow(n);
            auto *keyItem = new QTableWidgetItem(ui::icon(ui::Glyph::Block), name);
            keyItem->setToolTip(name);
            list->setItem(n, 0, keyItem);
            auto *count = new QTableWidgetItem(QString::number(b.references));
            count->setTextAlignment(Qt::AlignCenter);
            list->setItem(n, 1, count);
            list->setItem(n, 2, new QTableWidgetItem(b.attributes ? "含属性" : "普通块"));
            if (name == preferred)
                row = n;
        }
        bool hasRows = list->rowCount() > 0;
        stack->setCurrentIndex(hasRows ? 0 : 1);
        if (hasRows)
            list->setCurrentCell(row, 0);
        else
            empty->setText(session.model().blocks.empty() ? "暂无块定义，先选中图形再创建块。" : "没有符合条件的块");
        sync();
    };
    connect(filter, &QLineEdit::textChanged, &dialog, [&] { refreshList(selected()); });
    connect(list, &QTableWidget::currentCellChanged, &dialog, sync);
    connect(list, &QTableWidget::cellDoubleClicked, &dialog,
            [&]
            {
                if (insert->isEnabled())
                    dialog.accept();
            });
    refreshList({});
    connect(create, &QPushButton::clicked, &dialog, [&] { dialog.done(2); });
    connect(insert, &QPushButton::clicked, &dialog, &QDialog::accept);
    auto change = [&](bool remove)
    {
        auto old = selected();
        if (old.isEmpty())
            return;
        try
        {
            QString next;
            if (remove)
            {
                if (QMessageBox::question(&dialog, "删除块定义", "确认删除未使用的块「" + old + "」？", QMessageBox::Yes | QMessageBox::No,
                                          QMessageBox::No) != QMessageBox::Yes)
                    return;
                session.apply({oda::DeleteBlock{old.toStdWString()}});
            }
            else
            {
                bool ok = false;
                next = QInputDialog::getText(&dialog, "重命名块", "新块名", QLineEdit::Normal, old, &ok).trimmed();
                if (!ok || next == old)
                    return;
                session.apply({oda::RenameBlock{old.toStdWString(), next.toStdWString()}});
            }
            finishEdit();
            filter->clear();
            refreshList(next);
        }
        catch (const std::exception &error)
        {
            QMessageBox::warning(&dialog, "未修改块", QString::fromUtf8(error.what()));
        }
    };
    connect(erase, &QPushButton::clicked, &dialog, [&] { change(true); });
    connect(rename, &QPushButton::clicked, &dialog, [&] { change(false); });
    int result = dialog.exec();
    if (result == 2)
        draftingDialog("BLOCK");
    else if (result == QDialog::Accepted && insert->isEnabled())
    {
        insert_ = {selected().toStdWString(), {}, scale->value(), angle->value() * pi / 180, session.layer()};
        activate(Tool::Insert);
    }
}
} // namespace pythonoda
