#pragma once
#include "recovery.h"
#include <QWidget>
#include <functional>
#include <optional>
#include <pythonoda/commands/session.h>
#include <pythonoda/oda/viewport.h>

namespace pythonoda
{
class Canvas final : public QWidget
{
public:
    enum class Tool
    {
        Select,
        Line,
        Circle
    };
    explicit Canvas(std::unique_ptr<oda::Drawing> drawing, QString name, bool recovered = false);
    std::unique_ptr<RecoverySlot> recovery;
    Session session;
    oda::Viewport view;
    QString title;

    QString path() const
    {
        return QString::fromStdWString(session.drawing().path().native());
    }

    std::function<void()> changed;
    std::function<void(QString)> note;
    std::function<void(QString)> coordinates;
    void activate(Tool tool);
    void refresh(bool fit = false);
    void execute(const QString &command);

    bool ready() const
    {
        return !frame_.isNull();
    }

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

private:
    void report(const std::exception &e);
    QImage frame_;
    Tool tool_ = Tool::Select;
    std::optional<Point3d> start_;
    std::optional<QPoint> box_, pan_;
    QPoint cursor_;
    bool initial_ = true;
};
} // namespace pythonoda
