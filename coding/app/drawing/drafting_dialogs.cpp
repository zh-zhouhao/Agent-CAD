#include "drawing/canvas.h"
#include "ui/icons.h"
#include <QAction>
#include <QComboBox>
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
#include <agentcad/commands/drafting.h>

namespace agentcad
{
namespace
{
class Form : public QDialog
{
public:
    /// 创建带表单以及确认、取消按钮的制图对话框。
    /// @param canvas 所属画布。
    /// @param title 窗口标题。
    /// @param action 确认按钮文字。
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

    /// 添加一个带上下限的实数输入框。
    /// @param title 字段标签。
    /// @param value 默认数值。
    /// @param min 最小值。
    /// @param max 最大值。
    QDoubleSpinBox *number(QString title, double value, double min = -1e9, double max = 1e9)
    {
        auto *field = new QDoubleSpinBox;
        field->setDecimals(6);
        field->setRange(min, max);
        field->setValue(value);
        form->addRow(title, field);
        return field;
    }

    /// 添加一个用于阵列数量的整数输入框。
    /// @param title 字段标签。
    /// @param n 默认数量。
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

/// 处理需要表单输入的制图命令，必要时进入后续点选阶段。
/// @param token 已标准化的命令词。
bool Canvas::draftingDialog(const QString &token)
{
    const auto &ids = session.selection();
    if (token == "BOX" || token == "CYLINDER" || token == "SPHERE")
    {
        cancelPreview();
        const bool box = token == "BOX", sphere = token == "SPHERE";
        Form form(this, box ? "长方体" : sphere ? "球体" : "圆柱体", "创建");
        form.setObjectName("primitiveForm");
        form.form->addRow(new QLabel(box ? "最小角点（世界坐标）" : sphere ? "球心（世界坐标）" : "底面圆心（世界坐标）"));
        auto *x = form.number("X", 0);
        auto *y = form.number("Y", 0);
        auto *z = form.number("Z", 0);
        auto *size = form.number(box ? "长度 X" : "半径", box ? 100 : 10, 1e-6);
        auto *width = box ? form.number("宽度 Y", 60, 1e-6) : nullptr;
        auto *height = sphere ? nullptr : form.number("高度 Z", 10, 1e-6);
        form.form->addRow("图层", new QLabel(QString::fromStdWString(session.layer())));
        if (form.exec())
        {
            // 把数字输入转换成命令文本，保留足够的往返精度。
            // 参数 field 为数值输入框。
            auto value = [](QDoubleSpinBox *field) { return QString::number(field->value(), 'g', 17); };
            auto line = token + " " + value(x) + "," + value(y) + "," + value(z) + " " + value(size);
            if (width)
                line += " " + value(width);
            if (height)
                line += " " + value(height);
            execute(line);
        }
        return true;
    }
    if (token == "ROTATE3D")
    {
        cancelPreview();
        if (ids.size() != 1 || !std::holds_alternative<SolidInfo>(session.model().entities.at(*ids.begin()).geometry))
            throw std::invalid_argument("请先选择一个三维实体");
        Form form(this, "绕空间轴旋转", "旋转");
        auto *first = new QLineEdit("0,0,0");
        auto *second = new QLineEdit("1,0,0");
        form.form->addRow("轴起点 XYZ", first);
        form.form->addRow("轴终点 XYZ", second);
        auto *angle = form.number("角度（°）", 90);
        form.form->addRow(new QLabel("从起点指向终点，正角遵循右手定则。"));
        if (form.exec())
        {
            // 先按坐标解析两个输入框，防止空格改变命令的参数位置。
            // 解析空间点输入并输出命令可读的 X、Y、Z 字符串。
            // 参数 field 为空间点输入框。
            auto xyz = [](QLineEdit *field)
            {
                auto p = input::spatialPoint(field->text());
                return QString("%1,%2,%3").arg(p.x, 0, 'g', 17).arg(p.y, 0, 'g', 17).arg(p.z, 0, 'g', 17);
            };
            execute("ROTATE3D " + xyz(first) + " " + xyz(second) + " " + QString::number(angle->value(), 'g', 17));
        }
        return true;
    }
    if (token == "EXTRUDE")
    {
        cancelPreview();
        if (ids.size() != 1)
            throw std::invalid_argument("请先选择一个圆或闭合多段线");
        Form form(this, "拉伸轮廓", "拉伸");
        form.setObjectName("extrudeForm");
        auto *height = form.number("高度 Z", 10);
        form.form->addRow(new QLabel("正值向上，负值向下。保留原轮廓。"));
        if (form.exec())
            execute("EXTRUDE " + QString::number(height->value(), 'g', 17));
        return true;
    }
    if (token == "UNION" || token == "SUBTRACT" || token == "INTERSECT")
    {
        cancelPreview();
        if (ids.size() != 2)
            throw std::invalid_argument("请按住 Shift 选择两个三维实体");
        Form form(this, token == "UNION" ? "并集" : token == "SUBTRACT" ? "差集" : "交集", "执行");
        form.setObjectName("booleanForm");
        auto *target = new QComboBox;
        target->setObjectName("booleanTarget");
        target->addItem("请选择保留的主体");
        for (auto id : ids)
        {
            const auto &entity = session.model().entities.at(id);
            const auto *solid = std::get_if<SolidInfo>(&entity.geometry);
            if (!solid)
                throw std::invalid_argument("两个对象必须都是三维实体");
            const auto handle = QString::fromStdString(formatHandle(id));
            QString label = handle + "  ·  " + QString::fromStdWString(entity.layer);
            if (solid->extents)
            {
                const auto p = solid->extents->center();
                label += QString("  ·  中心 (%1, %2, %3)").arg(p.x).arg(p.y).arg(p.z);
                const auto a = solid->extents->minimum, b = solid->extents->maximum;
                label += QString("  ·  %1 × %2 × %3").arg(b.x - a.x).arg(b.y - a.y).arg(b.z - a.z);
            }
            target->addItem(label, handle);
        }
        form.form->addRow("主体", target);
        form.form->addRow(
            new QLabel(token == "SUBTRACT" ? "从主体中扣除另一实体。成功后移除工具体。" : "结果沿用主体的图层和句柄。成功后移除另一实体。"));
        auto *ok = form.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
        ok->setEnabled(false);
        // 只有下拉框选中了实际目标时才允许提交。
        // 参数 index 为当前下拉项索引。
        connect(target, qOverload<int>(&QComboBox::currentIndexChanged), ok, [ok](int index) { ok->setEnabled(index > 0); });
        if (form.exec() && target->currentIndex() > 0)
            execute(token + " " + target->currentData().toString() + " " + target->itemData(3 - target->currentIndex()).toString());
        return true;
    }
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
            session.apply({SetText{*ids.begin(), t.content, t.height, t.rotation}});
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
            // 根据行列数与选中对象数刷新矩形阵列的新增数量提示。
            auto updateCount = [&] {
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

/// 展示当前图纸的块定义，并提供插入、改名和删除操作。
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
    // 创建按钮并放入块管理对话框的按钮区。
    // 参数 label 为按钮显示文字。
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
    // 读取块定义表当前行的块名，无选中行时返回空字符串。
    auto selected = [&]
    {
        auto *item = list->item(list->currentRow(), 0);
        return item ? item->text() : QString();
    };
    // 按选中块的引用数和属性状态刷新重命名、删除和插入按钮。
    auto sync = [&]
    {
        auto it = session.model().blocks.find(selected().toStdWString());
        const bool exists = it != session.model().blocks.end();
        rename->setEnabled(exists);
        erase->setEnabled(exists && !it->second.references);
        insert->setEnabled(exists && !it->second.attributes);
    };
    // 按筛选文字重建块定义列表，并恢复首选项。
    // 参数 preferred 为优先重新选中的块名。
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
    // 筛选文字改变后重建块表，尽量保留当前选项。
    connect(filter, &QLineEdit::textChanged, &dialog, [&] { refreshList(selected()); });
    connect(list, &QTableWidget::currentCellChanged, &dialog, sync);
    connect(list, &QTableWidget::cellDoubleClicked, &dialog,
            // 双击可插入的块定义时结束选择对话框。
            [&]
            {
                if (insert->isEnabled())
                    dialog.accept();
            });
    refreshList({});
    // 用专用返回值通知外层流程进入新建块操作。
    connect(create, &QPushButton::clicked, &dialog, [&] { dialog.done(2); });
    connect(insert, &QPushButton::clicked, &dialog, &QDialog::accept);
    // 确认删除或收集新名称，提交修改后刷新块定义列表。
    // 参数 remove 为是否删除当前定义，其他情况执行重命名。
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
                session.apply({DeleteBlock{old.toStdWString()}});
            }
            else
            {
                bool ok = false;
                next = QInputDialog::getText(&dialog, "重命名块", "新块名", QLineEdit::Normal, old, &ok).trimmed();
                if (!ok || next == old)
                    return;
                session.apply({RenameBlock{old.toStdWString(), next.toStdWString()}});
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
    // 删除按钮走统一的块定义编辑流程。
    connect(erase, &QPushButton::clicked, &dialog, [&] { change(true); });
    // 重命名按钮走统一的块定义编辑流程。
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
} // namespace agentcad
