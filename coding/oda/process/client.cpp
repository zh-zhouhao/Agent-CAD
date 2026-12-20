#include "channel.h"
#include <QFile>
#include <QProcess>
#include <atomic>
#include <thread>

namespace pythonoda::oda
{
using ipc::Op;

namespace detail
{
namespace
{
std::atomic_flag active = ATOMIC_FLAG_INIT;

struct Pipe
{
    HANDLE reader = nullptr;
    HANDLE writer = nullptr;

    Pipe() = default;
    Pipe(const Pipe &) = delete;
    Pipe &operator=(const Pipe &) = delete;

    ~Pipe()
    {
        close(reader);
        close(writer);
    }

    static void close(HANDLE &end)
    {
        if (end)
            CloseHandle(end);
        end = nullptr;
    }

    void create(HANDLE &child)
    {
        if (!CreatePipe(&reader, &writer, nullptr, 65536) || !SetHandleInformation(child, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT))
            throw std::runtime_error("无法创建 ODA 工作进程管道");
    }
};
} // namespace

struct RuntimeState
{
    QProcess process;
    Pipe commands, replies;
    const std::thread::id owner = std::this_thread::get_id();

    RuntimeState()
    {
        if (active.test_and_set())
            throw std::logic_error("Only one ODA runtime may be active");
    }

    void start()
    {
        const auto bin = QString::fromWCharArray(PYTHONODA_WORKER_DIR);
        QFile paths(bin + "/oda-worker-path.txt");
        if (!paths.open(QIODevice::ReadOnly))
            throw std::runtime_error("请先构建 Release 版 oda_worker");
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("PATH", QString::fromUtf8(paths.readAll()).trimmed() + ";" + env.value("PATH"));
        env.remove("QT_PLUGIN_PATH");
        process.setProcessEnvironment(env);
        commands.create(commands.reader);
        replies.create(replies.writer);
        process.setCreateProcessArgumentsModifier(
            [this](QProcess::CreateProcessArguments *args)
            {
                args->inheritHandles = true;
                args->startupInfo->dwFlags |= STARTF_USESTDHANDLES;
                args->startupInfo->hStdInput = commands.reader;
                args->startupInfo->hStdOutput = replies.writer;
            });
        process.start(bin + "/oda_worker.exe", QStringList{});
        if (!process.waitForStarted())
            throw std::runtime_error(("无法启动 oda_worker.exe：" + process.errorString()).toStdString());
        Pipe::close(commands.reader);
        Pipe::close(replies.writer);
        if (call<quint32>(Op::Hello, 0) != ipc::version)
            throw std::runtime_error("ODA 工作进程版本不匹配，请重新构建");
    }

    ~RuntimeState()
    {
        if (process.state() != QProcess::NotRunning)
        {
            Pipe::close(commands.writer);
            Pipe::close(replies.reader);
            process.waitForFinished(5000);
        }
        active.clear();
    }

    template <class Result = void, class... Args> Result call(Op op, quint32 id, const Args &...args)
    {
        if (owner != std::this_thread::get_id())
            throw std::logic_error("ODA access requires the owning thread");
        QByteArray bytes;
        try
        {
            ipc::writePacket(commands.writer, ipc::pack(op, id, args...));
            bytes = ipc::readPacket(replies.reader);
        }
        catch (const ipc::Disconnected &)
        {
            process.waitForFinished(1000);
            const auto reason = process.state() == QProcess::NotRunning ? QString("退出码 0x%1").arg(quint32(process.exitCode()), 8, 16, QChar('0'))
                                                                        : QString("管道已关闭");
            throw std::runtime_error(QString("ODA 工作进程通信中断（操作 %1，%2）。请重新启动 CAD。\n%3")
                                         .arg(int(op))
                                         .arg(reason, QString::fromUtf8(process.readAllStandardError()))
                                         .toStdString());
        }
        ipc::Reader input(bytes);
        switch (input.get<ipc::Status>())
        {
        case ipc::Status::Invalid:
            throw std::invalid_argument(input.get<QByteArray>().toStdString());
        case ipc::Status::Logic:
            throw std::logic_error(input.get<QByteArray>().toStdString());
        case ipc::Status::Failed:
            throw std::runtime_error(input.get<QByteArray>().toStdString());
        case ipc::Status::Ok:
            break;
        default:
            throw std::runtime_error("Unknown ODA process response");
        }
        if constexpr (!std::is_void_v<Result>)
            return input.get<Result>();
    }

    void release(Op op, quint32 id) noexcept
    {
        try
        {
            call(op, id);
        }
        catch (const std::exception &error)
        {
            qWarning("%s", error.what());
        }
    }
};
} // namespace detail

Runtime::Runtime() : state_(std::make_shared<detail::RuntimeState>())
{
    state_->start();
}

Runtime::~Runtime() = default;

struct Drawing::Impl
{
    std::shared_ptr<detail::RuntimeState> runtime;
    quint32 id;

    template <class... Args> Impl(Runtime &host, Op op, const Args &...args) : runtime(host.state_), id(runtime->call<quint32>(op, 0, args...))
    {
    }

    ~Impl()
    {
        runtime->release(Op::Close, id);
    }
};

Drawing::Drawing(std::unique_ptr<Impl> impl) : impl_(std::move(impl))
{
}

Drawing::~Drawing() = default;

std::unique_ptr<Drawing> Drawing::create(Runtime &runtime)
{
    return std::unique_ptr<Drawing>(new Drawing(std::make_unique<Impl>(runtime, Op::Create)));
}

std::unique_ptr<Drawing> Drawing::open(Runtime &runtime, const std::filesystem::path &path)
{
    return std::unique_ptr<Drawing>(new Drawing(std::make_unique<Impl>(runtime, Op::Open, path)));
}

std::unique_ptr<Drawing> Drawing::recover(Runtime &runtime, const std::filesystem::path &path)
{
    return std::unique_ptr<Drawing>(new Drawing(std::make_unique<Impl>(runtime, Op::Recover, path)));
}

ModelSnapshot Drawing::snapshot() const
{
    return impl_->runtime->call<ModelSnapshot>(Op::Snapshot, impl_->id);
}

bool Drawing::interferes(Handle first, Handle second) const
{
    return impl_->runtime->call<bool>(Op::Interfere, impl_->id, first, second);
}

std::vector<Handle> Drawing::apply(const std::vector<Edit> &edits)
{
    return impl_->runtime->call<std::vector<Handle>>(Op::Apply, impl_->id, edits);
}

std::vector<EntityInfo> Drawing::previewCurve(const Edit &edit) const
{
    return impl_->runtime->call<std::vector<EntityInfo>>(Op::Preview, impl_->id, edit);
}

bool Drawing::atomic(const std::function<void()> &body)
{
    auto &runtime = *impl_->runtime;
    runtime.call(Op::Begin, impl_->id);
    try
    {
        body();
    }
    catch (...)
    {
        runtime.call(Op::Abort, impl_->id);
        throw;
    }
    return runtime.call<bool>(Op::Commit, impl_->id);
}

bool Drawing::undo()
{
    return impl_->runtime->call<bool>(Op::Undo, impl_->id);
}

bool Drawing::redo()
{
    return impl_->runtime->call<bool>(Op::Redo, impl_->id);
}

std::filesystem::path Drawing::path() const
{
    return impl_->runtime->call<std::filesystem::path>(Op::Path, impl_->id);
}

bool Drawing::hasWorkingFile() const
{
    return impl_->runtime->call<bool>(Op::Working, impl_->id);
}

void Drawing::saveAs(const std::filesystem::path &path)
{
    impl_->runtime->call(Op::SaveAs, impl_->id, path);
}

std::filesystem::path Drawing::save()
{
    return impl_->runtime->call<std::filesystem::path>(Op::Save, impl_->id);
}

void Drawing::saveCopy(const std::filesystem::path &path) const
{
    impl_->runtime->call(Op::Copy, impl_->id, path);
}

struct Viewport::Impl
{
    std::shared_ptr<Drawing::Impl> drawing;
    quint32 id;

    explicit Impl(Drawing &doc) : drawing(doc.impl_), id(drawing->runtime->call<quint32>(Op::CreateView, drawing->id))
    {
    }

    ~Impl()
    {
        drawing->runtime->release(Op::CloseView, id);
    }

    template <class Result = void, class... Args> Result call(Op op, const Args &...args) const
    {
        return drawing->runtime->call<Result>(op, id, args...);
    }
};

Viewport::Viewport(Drawing &drawing) : impl_(std::make_unique<Impl>(drawing))
{
}

Viewport::~Viewport() = default;

void Viewport::resize(int width, int height)
{
    impl_->call(Op::Resize, width, height);
}

void Viewport::orient(ViewAngles angles, bool hiddenLinesRemoved)
{
    impl_->call(Op::Orient, angles, hiddenLinesRemoved);
}

void Viewport::fit()
{
    impl_->call(Op::Fit);
}

void Viewport::zoomAt(QPointF anchor, double factor)
{
    impl_->call(Op::Zoom, anchor, factor);
}

void Viewport::pan(QPointF delta)
{
    impl_->call(Op::Pan, delta);
}

QImage Viewport::render()
{
    return impl_->call<QImage>(Op::Render);
}

QPointF Viewport::project(Point3d point) const
{
    return impl_->call<QPointF>(Op::Project, point);
}

Point3d Viewport::onPlane(QPointF pixel) const
{
    return impl_->call<Point3d>(Op::OnPlane, pixel);
}

std::vector<Handle> Viewport::select(QPoint from, QPoint to, bool crossing) const
{
    return impl_->call<std::vector<Handle>>(Op::Select, from, to, crossing);
}
} // namespace pythonoda::oda
