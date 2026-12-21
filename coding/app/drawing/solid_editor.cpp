#include "drawing/canvas.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace agentcad
{
namespace
{
// 显示值保留可读精度，未改动的字段使用原始 double。只改位置时避免意外缩放曲面。
struct ValueField
{
    QLineEdit *editor;
    double original;
    QString display;

    /// 读取数值字段，未修改时沿用完整精度的原值。
    double value() const
    {
        return editor->text().trimmed() == display ? original : input::number(editor->text());
    }
};
} // namespace

/// 弹出实体编辑表单，并在确认后一次提交尺寸和位置修改。
void Canvas::editSolidDialog()
{
    const auto &ids = session.selection();
    if (ids.size() != 1)
        throw std::invalid_argument("请选中一个三维实体");
    const auto id = *ids.begin();
    const auto revision = session.revision();
    const auto &item = session.model().entities.at(id);
    const auto *body = std::get_if<SolidInfo>(&item.geometry);
    if (!body || !body->extents)
        throw std::invalid_argument("请选中一个具有有效范围的三维实体");
    if (session.model().layers.at(item.layer).locked)
        throw std::invalid_argument("图层已锁定，请解锁后再编辑");
    const auto center = body->extents->center();
    const auto extent = body->extents->size();

    QDialog form(this);
    form.setObjectName("solidEditor");
    form.setWindowTitle("编辑实体 · 位置与尺寸");
    form.setMinimumWidth(440);
    auto *layout = new QVBoxLayout(&form);
    layout->addWidget(new QLabel("沿世界坐标轴设置包围盒，按新尺寸缩放整个实体。"));
    auto *fields = new QGridLayout;
    layout->addLayout(fields);
    fields->setHorizontalSpacing(12);
    fields->setVerticalSpacing(8);
    fields->addWidget(new QLabel("轴"), 0, 0);
    fields->addWidget(new QLabel("中心坐标"), 0, 1);
    fields->addWidget(new QLabel("包围盒尺寸"), 0, 2);
    // 添加实体编辑输入框，保留原始数值以供提交时比较。
    // 参数 row 为表单行索引，column 为表单列索引，name 为输入框对象名，value 为原始数值。
    auto field = [&](int row, int column, QString name, double value)
    {
        auto text = QString::number(value, 'g', 12);
        auto *edit = new QLineEdit(text);
        edit->setObjectName(name);
        edit->setAccessibleName(QString("XYZ").mid(row - 1, 1) + (column == 1 ? " 中心坐标" : " 包围盒尺寸"));
        edit->setToolTip(QString::number(value, 'g', 17));
        fields->addWidget(edit, row, column);
        return ValueField{edit, value, text};
    };
    for (int i = 0; i < 3; ++i)
        fields->addWidget(new QLabel(QString("XYZ").mid(i, 1)), i + 1, 0);
    const auto x = field(1, 1, "solidCenterX", center.x);
    const auto length = field(1, 2, "solidSizeX", extent.x);
    const auto y = field(2, 1, "solidCenterY", center.y);
    const auto width = field(2, 2, "solidSizeY", extent.y);
    const auto z = field(3, 1, "solidCenterZ", center.z);
    const auto height = field(3, 2, "solidSizeZ", extent.z);
    layout->addWidget(new QLabel("非等比缩放会同时改变孔和圆角，圆孔可能变为椭圆。"));
    auto *error = new QLabel;
    error->setWordWrap(true);
    error->setStyleSheet("color:#ff998b");
    error->setTextFormat(Qt::PlainText);
    error->hide();
    layout->addWidget(error);
    for (auto *edit : form.findChildren<QLineEdit *>())
        connect(edit, &QLineEdit::textChanged, error, &QLabel::hide);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText("应用");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &form, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &form,
            // 提交前校验弹窗打开时的图纸版本和选集，失败时保留表单供查看或更正。
            [&]
            {
                try
                {
                    // 模态对话框也会处理事件，必须确保修改仍指向打开对话框时的版本和实体。
                    if (session.busy() || revision != session.revision() || ids.size() != 1 || !ids.count(id))
                        throw std::runtime_error("图纸或选集已改变，请取消后重新选择实体");
                    session.editSolid(id, {x.value(), y.value(), z.value()}, {length.value(), width.value(), height.value()});
                    form.accept();
                }
                catch (const std::exception &e)
                {
                    error->setText(QString::fromUtf8(e.what()));
                    error->show();
                }
            });
    if (form.exec() == QDialog::Accepted && revision != session.revision())
    {
        refresh();
        if (changed)
            changed();
    }
}
} // namespace agentcad
