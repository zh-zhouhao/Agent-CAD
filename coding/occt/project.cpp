#include "model.h"
#include <BinTools.hxx>
#include <agentcad/storage/drawing_source.h>
#include <QCryptographicHash>
#include <QDataStream>
#include <QFile>
#include <set>
#include <sstream>

namespace agentcad::occt
{
namespace
{
constexpr int maxPayload = 256 * 1024 * 1024;
constexpr quint32 maxRecords = 1000000;

/// 格式约束不满足时中止工程解析或写入。
/// @param ok 应当成立的格式条件。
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

    /// 建立按工程版本约定编码的输出流。
    /// @param data 接收输出的字节缓冲区。
    explicit Writer(QByteArray &data) : out(&data, QIODevice::WriteOnly)
    {
        out.setVersion(QDataStream::Qt_5_15);
    }

    /// 按工程格式写入文本。
    /// @param v 待序列化文本。
    void text(const std::wstring &v)
    {
        out << QString::fromStdWString(v);
    }

    /// 按工程字段顺序写入模型点。
    /// @param p 待序列化点坐标。
    void pt(Point3d p)
    {
        out << p.x << p.y;
    }

    /// 写入一个实体及其几何字段，实体拓扑从模型取得。
    /// @param e 待序列化实体。
    /// @param id 模型空间句柄，块成员按约定传零。
    /// @param model 提供实体原生拓扑的模型。
    void item(const EntityInfo &e, Handle id, const Model &model)
    {
        text(e.layer);
        out << e.visible;
        // 把几何类型标记按单字节写入工程流。
        // 参数 value 为几何记录的类型标记。
        auto tag = [&](Tag value) { out << quint8(value); };
        std::visit(
            // 按几何变体写入类型标记及相应字段。
            // 参数 v 为要序列化的几何值。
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

    /// 从已校验的工程字节创建输入流。
    /// @param data 工程负载。
    explicit Reader(const QByteArray &data) : in(data)
    {
        in.setVersion(QDataStream::Qt_5_15);
        next = number<quint64>();
        require(next >= 2 && next < UINT64_MAX);
    }

    /// 读取指定类型的数值字段，并检查流状态。
    /// @tparam T 工程数据流中的数值字段类型。
    template <class T> T number()
    {
        T value{};
        in >> value;
        require(in.status() == QDataStream::Ok);
        return value;
    }

    /// 读取工程中的布尔标志并校验编码。
    bool flag()
    {
        auto x = number<quint8>();
        require(x <= 1);
        return x != 0;
    }

    /// 读取一个模型点的三个坐标分量。
    Point3d pt()
    {
        Point3d p{number<double>(), number<double>()};
        checkPoint(p);
        return p;
    }

    /// 读取并校验唯一的持久句柄。
    Handle id()
    {
        auto value = number<quint64>();
        require(value && value < next && seen.insert(value).second);
        return value;
    }

    /// 读取并校验集合元素数量。
    quint32 count()
    {
        auto size = number<quint32>();
        require(size <= remaining && size <= in.device()->bytesAvailable());
        remaining -= size;
        return size;
    }

    /// 读取有长度上限的 UTF-16 文本。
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

    /// 解析单个几何实体，并给模型登记拓扑或块引用。
    /// @param model 读入中的工程模型。
    /// @param key 实体句柄，块成员按约定传零。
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
            // 先还原 B-Rep，再从实际拓扑重算快照中的体积和包围盒。
            BinTools::Read(shape, stream);
            require(!stream.fail() && stream.peek() == std::char_traits<char>::eof());
            e.geometry = measure(shape);
            break;
        }
        default:
            require(false);
        }
        validate(e);
        return e;
    }
};
} // namespace

/// 把模型、下一句柄和数据校验信息写成工程文件。
/// @param path 目标暂存路径。
/// @param model 要序列化的模型。
/// @param next 下一个可分配的持久句柄。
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

/// 验证文件头和内容后重建模型以及句柄分配位置。
/// @param path 工程输入文件路径。
/// @param next 接收下一可用句柄的输出参数。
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
    // 读取并验证名称，在当前名称集合内检查不区分大小写的唯一性。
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
    // 块定义已载入，读取模型空间实体时可以解析块引用并重建引用计数。
    for (auto n = r.count(); n; --n)
    {
        auto id = r.id();
        m.entities.emplace(id, r.item(model, id));
    }
    require(r.in.atEnd());
    next = r.next;
    return model;
}
} // namespace agentcad::occt
