#include "channel.h"
#include <QCoreApplication>
#include <cstdio>

namespace pythonoda::oda::ipc
{
namespace
{
// 只用父进程创建的匿名管道。调试停止或宿主崩溃时，读到 EOF 就退出并回滚未完成的事务。
struct Rollback
{
};

QByteArray request()
{
    return readPacket(GetStdHandle(STD_INPUT_HANDLE));
}

void reply(const QByteArray &data)
{
    writePacket(GetStdHandle(STD_OUTPUT_HANDLE), data);
}

template <class... T> void success(const T &...values)
{
    reply(pack(Status::Ok, values...));
}

class Server
{
public:
    void dispatch(Reader &input, Op op, quint32 id)
    {
        try
        {
            execute(input, op, id);
        }
        catch (const std::invalid_argument &error)
        {
            reply(pack(Status::Invalid, QByteArray(error.what())));
        }
        catch (const std::logic_error &error)
        {
            reply(pack(Status::Logic, QByteArray(error.what())));
        }
        catch (const std::exception &error)
        {
            reply(pack(Status::Failed, QByteArray(error.what())));
        }
    }

private:
    Runtime runtime;
    quint32 next = 0;
    std::map<quint32, std::unique_ptr<Drawing>> drawings;
    std::map<quint32, std::unique_ptr<Viewport>> views;

    // 原来的 Drawing::atomic 仍持有整个 ODA 事务。宿主回调中的读写在这个栈帧内执行。
    void transaction(quint32 id)
    {
        try
        {
            const auto changed = drawings.at(id)->atomic(
                [&]
                {
                    success();
                    for (;;)
                    {
                        auto bytes = request();
                        Reader input(bytes);
                        Op op;
                        quint32 target;
                        input(op, target);
                        if (target == id && op == Op::Commit)
                            return;
                        if (target == id && op == Op::Abort)
                            throw Rollback{};
                        dispatch(input, op, target);
                    }
                });
            success(changed);
        }
        catch (const Rollback &)
        {
            success();
        }
    }

    void execute(Reader &input, Op op, quint32 id)
    {
        using Path = std::filesystem::path;
        switch (op)
        {
        case Op::Hello:
            return success(version);
        case Op::Create:
            drawings.emplace(++next, Drawing::create(runtime));
            return success(next);
        case Op::Open:
            drawings.emplace(++next, Drawing::open(runtime, input.get<Path>()));
            return success(next);
        case Op::Recover:
            drawings.emplace(++next, Drawing::recover(runtime, input.get<Path>()));
            return success(next);
        case Op::Close:
            drawings.erase(id);
            break;
        case Op::Snapshot:
            return success(drawings.at(id)->snapshot());
        case Op::Interfere:
        {
            const auto first = input.get<Handle>();
            const auto second = input.get<Handle>();
            return success(drawings.at(id)->interferes(first, second));
        }
        case Op::Apply:
            return success(drawings.at(id)->apply(input.get<std::vector<Edit>>()));
        case Op::Preview:
            return success(drawings.at(id)->previewCurve(input.get<Edit>()));
        case Op::Begin:
            return transaction(id);
        case Op::Undo:
            return success(drawings.at(id)->undo());
        case Op::Redo:
            return success(drawings.at(id)->redo());
        case Op::Path:
            return success(drawings.at(id)->path());
        case Op::Working:
            return success(drawings.at(id)->hasWorkingFile());
        case Op::SaveAs:
            drawings.at(id)->saveAs(input.get<Path>());
            break;
        case Op::Save:
            return success(drawings.at(id)->save());
        case Op::Copy:
            drawings.at(id)->saveCopy(input.get<Path>());
            break;
        case Op::CreateView:
            views.emplace(++next, std::make_unique<Viewport>(*drawings.at(id)));
            return success(next);
        case Op::CloseView:
            views.erase(id);
            break;
        case Op::Resize:
        {
            int width, height;
            input(width, height);
            views.at(id)->resize(width, height);
            break;
        }
        case Op::Orient:
        {
            ViewAngles angles;
            bool hidden;
            input(angles, hidden);
            views.at(id)->orient(angles, hidden);
            break;
        }
        case Op::Fit:
            views.at(id)->fit();
            break;
        case Op::Zoom:
        {
            QPointF anchor;
            double factor;
            input(anchor, factor);
            views.at(id)->zoomAt(anchor, factor);
            break;
        }
        case Op::Pan:
            views.at(id)->pan(input.get<QPointF>());
            break;
        case Op::Render:
            return success(views.at(id)->render());
        case Op::Project:
            return success(views.at(id)->project(input.get<Point3d>()));
        case Op::OnPlane:
            return success(views.at(id)->onPlane(input.get<QPointF>()));
        case Op::Select:
        {
            QPoint from, to;
            bool crossing;
            input(from, to, crossing);
            return success(views.at(id)->select(from, to, crossing));
        }
        default:
            throw std::logic_error("Unexpected ODA operation");
        }
        success();
    }
};
} // namespace

int serve()
{
    try
    {
        Server server;
        for (;;)
        {
            auto bytes = request();
            Reader input(bytes);
            Op op;
            quint32 id;
            input(op, id);
            server.dispatch(input, op, id);
        }
    }
    catch (const Disconnected &)
    {
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
} // namespace pythonoda::oda::ipc

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    return pythonoda::oda::ipc::serve();
}
