#include "model.h"
#include <BinTools.hxx>
#include <QCryptographicHash>
#include <QDataStream>
#include <QFile>
#include <set>
#include <sstream>

namespace pythonoda::oda::occt
{
namespace
{
constexpr int maxPayload = 256 * 1024 * 1024;
constexpr quint32 maxRecords = 1000000;

void require(bool ok)
{
    if (!ok)
        throw std::runtime_error("工程版本不受支持、数据损坏或超出读取限制");
}
// 版本 1 使用 Qt 5.15 大端流，固定字段顺序与图元编号。不写 C++ 对象布局、指针、三角网格或历史栈。
enum class Tag : quint8
{
    Line = 1,
    Circle,
    Arc,
    Path,
    Text,
    Dimension,
    Block,
    Solid
};

struct Writer
{
    QDataStream out;

    explicit Writer(QByteArray &data) : out(&data, QIODevice::WriteOnly)
    {
        out.setVersion(QDataStream::Qt_5_15);
    }

    void text(const std::wstring &v)
    {
        out << QString::fromStdWString(v);
    }

    void pt(Point3d p)
    {
        out << p.x << p.y;
    }

    void item(const EntityInfo &e, Handle id, const Model &model)
    {
        text(e.layer);
        out << e.visible;
        auto tag = [&](Tag value) { out << quint8(value); };
        std::visit(
            [&](const auto &v)
            {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, Line>)
                {
                    tag(Tag::Line);
                    pt(v.start);
                    pt(v.end);
                }
                else if constexpr (std::is_same_v<T, Circle>)
                {
                    tag(Tag::Circle);
                    pt(v.center);
                    out << v.radius;
                }
                else if constexpr (std::is_same_v<T, Arc>)
                {
                    tag(Tag::Arc);
                    pt(v.center);
                    out << v.radius << v.start << v.sweep;
                }
                else if constexpr (std::is_same_v<T, Polyline>)
                {
                    tag(Tag::Path);
                    out << v.closed << quint32(v.points.size());
                    for (auto p : v.points)
                        pt(p);
                }
                else if constexpr (std::is_same_v<T, TextLabel>)
                {
                    tag(Tag::Text);
                    pt(v.position);
                    text(v.content);
                    out << v.height << v.rotation;
                }
                else if constexpr (std::is_same_v<T, Dimension>)
                {
                    tag(Tag::Dimension);
                    out << quint8(v.kind);
                    pt(v.first);
                    pt(v.second);
                    pt(v.location);
                    out << v.rotation << v.leader;
                }
                else if constexpr (std::is_same_v<T, BlockInstance>)
                {
                    tag(Tag::Block);
                    text(v.name);
                    pt(v.position);
                    out << v.scale.x << v.scale.y << v.rotation;
                }
                else if constexpr (std::is_same_v<T, SolidInfo>)
                {
                    tag(Tag::Solid);
                    std::ostringstream stream(std::ios::binary);
                    BinTools::Write(model.shapes.at(id), stream, false, false, BinTools_FormatVersion_CURRENT);
                    auto bytes = stream.str();
                    require(stream.good() && bytes.size() <= maxPayload);
                    out << quint32(bytes.size());
                    require(out.writeRawData(bytes.data(), int(bytes.size())) == int(bytes.size()));
                }
                else
                    require(false);
            },
            e.geometry);
        require(out.status() == QDataStream::Ok && out.device()->pos() <= maxPayload);
    }
};

struct Reader
{
    QDataStream in;
    std::set<Handle> seen;
    Handle next;
    quint32 remaining = maxRecords;

    explicit Reader(const QByteArray &data) : in(data)
    {
        in.setVersion(QDataStream::Qt_5_15);
        next = number<quint64>();
        require(next >= 2 && next < UINT64_MAX);
    }

    template <class T> T number()
    {
        T value{};
        in >> value;
        require(in.status() == QDataStream::Ok);
        return value;
    }

    bool flag()
    {
        auto x = number<quint8>();
        require(x <= 1);
        return x != 0;
    }

    Point3d pt()
    {
        Point3d p{number<double>(), number<double>()};
        checkPoint(p);
        return p;
    }

    Handle id()
    {
        auto value = number<quint64>();
        require(value && value < next && seen.insert(value).second);
        return value;
    }

    quint32 count()
    {
        auto size = number<quint32>();
        require(size <= remaining && size <= in.device()->bytesAvailable());
        remaining -= size;
        return size;
    }

    std::wstring text()
    {
        // 先按 UTF-16 字节数限长再分配，不能让文件内的长度直接驱动 Qt 扩容。
        const auto n = number<quint32>();
        require(n > 0 && n <= 510 && n % 2 == 0);
        std::wstring value;
        for (quint32 i = 0; i < n / 2; ++i)
            value.push_back(wchar_t(number<quint16>()));
        return value;
    }

    EntityInfo item(Model &model, Handle key)
    {
        EntityInfo e;
        e.layer = text();
        require(model.data.layers.count(e.layer) != 0);
        e.visible = flag();
        const auto tag = Tag(number<quint8>());
        if (!key)
            require(tag >= Tag::Line && tag <= Tag::Text);
        switch (tag)
        {
        case Tag::Line:
            e.geometry = Line{pt(), pt()};
            break;
        case Tag::Circle:
            e.geometry = Circle{pt(), number<double>()};
            break;
        case Tag::Arc:
            e.geometry = Arc{pt(), number<double>(), number<double>(), number<double>()};
            break;
        case Tag::Path:
        {
            Polyline path;
            path.closed = flag();
            for (auto n = count(); n; --n)
                path.points.push_back(pt());
            e.geometry = std::move(path);
            break;
        }
        case Tag::Text:
            e.geometry = TextLabel{pt(), text(), number<double>(), number<double>()};
            break;
        case Tag::Dimension:
            e.geometry = Dimension{DimensionKind(number<quint8>()), pt(), pt(), pt(), number<double>(), number<double>()};
            break;
        case Tag::Block:
        {
            const auto name = text();
            auto pos = pt();
            auto x = number<double>();
            auto y = number<double>();
            require(model.data.blocks.count(name) != 0);
            ++model.data.blocks.at(name).references;
            e.geometry = BlockInstance{name, pos, {x, y, x}, number<double>()};
            break;
        }
        case Tag::Solid:
        {
            const auto size = number<quint32>();
            require(size && size <= in.device()->bytesAvailable());
            std::string bytes(size, '\0');
            require(in.readRawData(bytes.data(), int(size)) == int(size));
            std::istringstream stream(bytes, std::ios::binary);
            auto &shape = model.shapes[key];
            BinTools::Read(shape, stream);
            require(!stream.fail() && stream.peek() == std::char_traits<char>::eof());
            e.geometry = measure(shape);
            break;
        }
        default:
            require(false);
        }
        e.type = e.scriptType();
        validate(e);
        return e;
    }
};
} // namespace

void writeProject(const QString &path, const Model &model, Handle next)
{
    QByteArray data;
    Writer w(data);
    const auto &m = model.data;
    w.out << quint64(next);
    w.text(m.currentLayer);
    w.out << quint32(m.layers.size());
    for (const auto &[name, layer] : m.layers)
    {
        w.text(name);
        w.out << quint64(model.layerIds.at(name)) << layer.locked << layer.off << layer.frozen;
    }
    w.out << quint32(m.blocks.size());
    for (const auto &[name, block] : m.blocks)
    {
        w.text(name);
        w.out << quint64(block.handle);
        w.pt(block.origin);
        const auto &members = model.definitions.at(block.handle);
        w.out << quint32(members.size());
        for (const auto &e : members)
            w.item(e, 0, model);
    }
    w.out << quint32(m.entities.size());
    for (const auto &[id, e] : m.entities)
    {
        w.out << quint64(id);
        w.item(e, id, model);
    }
    require(w.out.status() == QDataStream::Ok && data.size() <= maxPayload);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write(storage::projectSignature, 6) != 6 ||
        file.write(QCryptographicHash::hash(data, QCryptographicHash::Sha256)) != 32 || file.write(data) != data.size() || !file.flush())
        throw std::runtime_error("无法写入工程暂存文件");
}

Model readProject(const QString &path, Handle &next)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly) && file.size() <= maxPayload + 38 && file.read(6) == storage::projectSignature);
    auto checksum = file.read(32);
    auto payload = file.read(maxPayload + 1);
    require(file.atEnd() && payload.size() <= maxPayload && checksum == QCryptographicHash::hash(payload, QCryptographicHash::Sha256));
    Reader r(payload);
    Model model;
    auto &m = model.data;
    m.layers.clear();
    model.layerIds.clear();
    m.currentLayer = r.text();
    std::set<QString> unique;
    auto name = [&]
    {
        auto value = r.text();
        validateName(value);
        require(unique.insert(QString::fromStdWString(value).toCaseFolded()).second);
        return value;
    };
    for (auto n = r.count(); n; --n)
    {
        auto key = name();
        model.layerIds[key] = r.id();
        m.layers[key] = {r.flag(), r.flag(), r.flag()};
    }
    require(m.layers.count(L"0") && m.layers.count(m.currentLayer));
    unique.clear();
    for (auto n = r.count(); n; --n)
    {
        auto key = name();
        auto id = r.id();
        m.blocks[key] = {id, r.pt()};
        auto &members = model.definitions[id];
        for (auto k = r.count(); k; --k)
            members.push_back(r.item(model, 0));
        require(!members.empty());
    }
    for (auto n = r.count(); n; --n)
    {
        auto id = r.id();
        m.entities.emplace(id, r.item(model, id));
    }
    require(r.in.atEnd());
    next = r.next;
    return model;
}
} // namespace pythonoda::oda::occt
