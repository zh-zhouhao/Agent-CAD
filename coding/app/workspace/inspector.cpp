#include "assistant/assistant_panel.h"
#include "recording/recording_window.h"
#include "scripting/python_console.h"
#include "ui/icons.h"
#include "workspace/workspace.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTableWidget>
#include <cmath>

namespace agentcad
{
namespace
{
/// 把模型坐标格式化为属性面板可读的字符串。
/// @param p 要显示的模型点。
QString formatPoint(Point3d p)
{
    return QString("%1, %2, %3").arg(p.x, 0, 'g', 9).arg(p.y, 0, 'g', 9).arg(p.z, 0, 'g', 9);
}

/// 将模型中的宽字符串名称转换为 Qt 显示文本。
/// @param value 模型名称。
QString displayName(const std::wstring &value)
{
    return QString::fromStdWString(value);
}
} // namespace

/// 按过滤输入控制图层行的可见性，再同步图层动作。
void Workspace::filterLayers()
{
    const auto filter = layerFilter_->text().trimmed();
    for (int i = 0; i < layers_->count(); ++i)
    {
        auto *row = layers_->item(i);
        row->setHidden(!row->data(Qt::UserRole).toString().contains(filter, Qt::CaseInsensitive));
    }
    syncLayerActions();
}

/// 按当前图层、锁定状态和选集更新图层操作按钮。
void Workspace::syncLayerActions()
{
    const auto *row = layers_->currentItem();
    const bool active = current() && row && !row->isHidden();
    assignLayer_->setEnabled(active && !current()->session.selection().empty());
    if (current())
    {
        const auto name = displayName(current()->session.layer());
        currentLayer_->setCurrentIndex(layers_->currentRow());
        currentLayer_->setToolTip("绘制图层   " + name);
    }
    lockLayer_->setEnabled(active);
    hideLayer_->setEnabled(active);
    if (!active)
        return;
    const auto &s = current()->session;
    const auto &state = s.model().layers.at(s.layer());
    lockLayer_->setIcon(ui::icon(state.locked ? ui::Glyph::Unlock : ui::Glyph::Lock));
    hideLayer_->setIcon(ui::icon(state.off ? ui::Glyph::Visible : ui::Glyph::Hidden));
    lockLayer_->setText(state.locked ? "解锁" : "锁定");
    hideLayer_->setText(state.frozen ? "已冻结" : state.off ? "显示" : "隐藏");
    hideLayer_->setEnabled(!state.frozen);
}

/// 根据当前画布重建图层、对象属性、摘要和相关工具状态。
void Workspace::sync()
{
    // 刷新会清空并重建图层列表，屏蔽选择信号以免把界面回显当成用户切层。
    const QSignalBlocker block(layers_);
    syncActions();
    currentLayer_->clear();
    layers_->clear();
    properties_->setRowCount(0);
    selection_->clear();
    summary_->clear();
    syncLayerActions();
    auto *page = current();
    if (assistantPanel_)
        assistantPanel_->sync();
    if (pythonConsole_)
        pythonConsole_->bind(page);
    if (recorder_)
        recorder_->sync();
    if (!page)
    {
        setWindowTitle(QApplication::applicationName() + "   ·   本机评估版");
        return;
    }
    const auto &session = page->session;
    const auto &model = session.model();
    tabs_->setTabText(tabs_->currentIndex(), page->title + (session.modified() ? " *" : ""));
    setWindowTitle(tabs_->tabText(tabs_->currentIndex()) + "   —   " + QApplication::applicationName() + "   ·   本机评估版");
    for (const auto &[name, state] : model.layers)
    {
        auto *row =
            new QListWidgetItem(displayName(name) + (state.locked ? "   · 锁定" : "") + (state.off || state.frozen ? "   · 隐藏" : ""), layers_);
        row->setData(Qt::UserRole, displayName(name));
        row->setIcon(ui::icon(state.locked ? ui::Glyph::Lock : state.off || state.frozen ? ui::Glyph::Hidden : ui::Glyph::Layer));
        currentLayer_->addItem(row->icon(), displayName(name));
        row->setToolTip(row->text());
        if (name == session.layer())
            layers_->setCurrentItem(row);
    }
    filterLayers();
    summary_->setText(QString("模型空间     %1      |      实体  %2      图层  %3")
                          .arg(model.insertionUnits == 4 ? "毫米" : "图纸单位")
                          .arg(model.entities.size())
                          .arg(model.layers.size()));
    selection_->setText(session.selection().empty() ? "当前图纸" : QString("已选择  %1  个对象").arg(session.selection().size()));
    // 添加一行属性，并为可编辑项保存命令草稿。
    // 参数 label 为左列属性名，value 为右列属性值，edit 为双击时使用的命令文本，空值表示只读。
    auto entry = [&](const QString &label, const QString &value, const QString &edit = {})
    {
        const int row = properties_->rowCount();
        properties_->insertRow(row);
        auto *key = new QTableWidgetItem(label);
        key->setForeground(QColor("#a3b7cd"));
        properties_->setItem(row, 0, key);
        auto *cell = new QTableWidgetItem(value);
        cell->setToolTip(value);
        properties_->setItem(row, 1, cell);
        // 可编辑行把命令文本单独存入 UserRole，供双击处理读取，显示值仍放在表格中。
        if (!edit.isEmpty())
        {
            cell->setData(Qt::UserRole, edit);
            cell->setForeground(QColor("#5fdec0"));
            cell->setIcon(ui::icon(ui::Glyph::Edit));
            cell->setToolTip(value + "\n双击编辑，按 Esc 取消");
        }
    };
    if (const auto *measurement = page->measurement())
    {
        if (const auto *gap = std::get_if<Clearance>(measurement))
        {
            entry("最小间距", QString::number(gap->distance, 'g', 12) + " mm");
            entry("最近点 A", formatPoint(gap->first));
            entry("最近点 B", formatPoint(gap->second));
        }
        else if (const auto *hit = std::get_if<occt::TopologyHit>(measurement))
        {
            const auto label = hit->kind == occt::PickKind::Face ? "面" : hit->kind == occt::PickKind::Edge ? "边" : "顶点";
            entry("当前拓扑", QString("%1 #%2").arg(label).arg(hit->index));
            entry("命中点 XYZ", formatPoint(hit->point));
            if (hit->area)
                entry("面面积", QString::number(*hit->area, 'g', 12) + " mm²");
            if (hit->normal)
                entry("外法向", formatPoint({hit->normal->x, hit->normal->y, hit->normal->z}));
            if (hit->length)
                entry("边长", QString::number(*hit->length, 'g', 12) + " mm");
            if (hit->radius)
                entry("半径", QString::number(*hit->radius, 'g', 12) + " mm");
        }
        else
        {
            const auto &info = std::get<SolidInspection>(*measurement);
            entry("拓扑检查", info.valid ? "有效" : "异常");
            entry("体 / 面 / 边 / 点", QString("%1 / %2 / %3 / %4").arg(info.solids).arg(info.faces).arg(info.edges).arg(info.vertices));
            entry("表面积", QString::number(info.area, 'g', 12) + " mm²");
            entry("均质体质心", formatPoint(info.centroid));
        }
    }
    if (session.selection().size() != 1)
    {
        entry("文档", page->title);
        entry("状态", session.modified() ? "有未保存修改" : page->path().isEmpty() ? "新图" : "无未保存修改");
        entry("保存", session.document().hasWorkingFile() ? "工作图 · 自动备份" : "另存为新图");
        return;
    }
    const auto id = *session.selection().begin();
    const auto &item = model.entities.at(id);
    const bool writable = item.planar() && !model.layers.at(item.layer).locked;
    // 为可写点属性生成包含当前坐标的编辑命令。
    // 参数 op 为编辑命令名，p 为当前模型点。
    auto editPoint = [&](const QString &op, Point3d p)
    { return writable ? op + " " + QString::number(p.x, 'g', 17) + "," + QString::number(p.y, 'g', 17) : QString(); };
    entry("类型", displayName(item.type()));
    entry("句柄", QString::fromStdString(formatHandle(id)));
    entry("图层", displayName(item.layer));
    if (const auto *solid = std::get_if<SolidInfo>(&item.geometry))
    {
        if (solid->extents)
        {
            const auto low = solid->extents->minimum, high = solid->extents->maximum;
            const auto edit = model.layers.at(item.layer).locked ? QString{} : QString("EDIT3D");
            entry("中心 XYZ", formatPoint(solid->extents->center()), edit);
            entry("最小点 XYZ", formatPoint(low));
            entry("最大点 XYZ", formatPoint(high));
            entry("包围盒尺寸", formatPoint({high.x - low.x, high.y - low.y, high.z - low.z}), edit);
        }
        entry("体积（mm³）", solid->volume ? QString::number(*solid->volume, 'g', 12) : QString("不可用"));
    }
    if (const auto *t = std::get_if<TextLabel>(&item.geometry))
    {
        entry("文字", displayName(t->content));
        entry("插入点", formatPoint(t->position));
        entry("字高", QString::number(t->height, 'g', 10));
        entry("旋转角", QString::number(t->rotation * 180 / pi, 'g', 10) + "°");
    }
    if (const auto *d = std::get_if<Dimension>(&item.geometry))
    {
        entry("标注", d->kind == DimensionKind::Aligned  ? "对齐"
                      : d->kind == DimensionKind::Linear ? "线性"
                      : d->kind == DimensionKind::Radius ? "半径"
                                                         : "直径");
        if (item.planar())
            entry("几何尺寸", QString::number(d->measurement(), 'g', 10));
        entry("第一点", formatPoint(d->first));
        entry("第二点", formatPoint(d->second));
    }
    if (const auto *b = std::get_if<BlockInstance>(&item.geometry))
    {
        entry("块名", displayName(b->name));
        entry("插入点", formatPoint(b->position));
        entry("比例 X / Y", QString("%1 / %2").arg(b->scale.x).arg(b->scale.y));
        entry("旋转角", QString::number(b->rotation * 180 / pi, 'g', 10) + "°");
    }
    if (const auto *line = std::get_if<Line>(&item.geometry))
    {
        entry("起点", formatPoint(line->start), editPoint("STARTPOINT", line->start));
        entry("终点", formatPoint(line->end), editPoint("ENDPOINT", line->end));
        entry("长度", QString::number(std::hypot(line->end.x - line->start.x, line->end.y - line->start.y, line->end.z - line->start.z), 'g', 10));
    }
    if (const auto *arc = std::get_if<Arc>(&item.geometry))
    {
        entry("圆心", formatPoint(arc->center));
        entry("半径", QString::number(arc->radius, 'g', 10));
        entry("圆心角", QString::number(arc->sweep * 180 / pi, 'g', 10) + "°");
        entry("弧长", QString::number(arc->radius * arc->sweep, 'g', 10));
        if (item.planar())
        {
            entry("起点", formatPoint(arcPoint(*arc, 0)));
            entry("终点", formatPoint(arcPoint(*arc, 1)));
        }
    }
    if (const auto *path = std::get_if<Polyline>(&item.geometry))
    {
        entry("顶点数", QString::number(path->points.size()));
        entry("闭合", path->closed ? "是" : "否");
        if (item.planar() && !path->points.empty())
        {
            double length = 0;
            for (std::size_t i = 1; i < path->points.size() + std::size_t(path->closed); ++i)
            {
                const auto a = path->points[i - 1], b = path->points[i % path->points.size()];
                length += std::hypot(b.x - a.x, b.y - a.y);
            }
            entry("总长", QString::number(length, 'g', 10));
        }
    }
    if (const auto *circle = std::get_if<Circle>(&item.geometry))
    {
        entry("圆心", formatPoint(circle->center), editPoint("CENTER", circle->center));
        entry("半径", QString::number(circle->radius, 'g', 10), writable ? "RADIUS " + QString::number(circle->radius, 'g', 17) : QString());
        entry("直径", QString::number(circle->radius * 2, 'g', 10));
        const auto n = circle->normal;
        entry("法向", formatPoint({n.x, n.y, n.z}));
    }
}

} // namespace agentcad
