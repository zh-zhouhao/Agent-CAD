#pragma once

#include <QDataStream>
#include <pythonoda/oda/viewport.h>
#include <stdexcept>

namespace pythonoda::oda::ipc
{
// 仅在同一工作树内的 Debug 宿主和 Release 工作进程之间传值，不能跨 CRT 传 STL 或 SDK 对象。
constexpr quint32 version = 6;
constexpr quint32 maxPacket = 512u * 1024 * 1024;

enum class Op : quint8
{
    Hello,
    Create,
    Open,
    Recover,
    Close,
    Snapshot,
    Apply,
    Preview,
    Begin,
    Commit,
    Abort,
    Undo,
    Redo,
    Path,
    Working,
    SaveAs,
    Save,
    Copy,
    CreateView,
    CloseView,
    Resize,
    Fit,
    Zoom,
    Pan,
    Render,
    Project,
    OnPlane,
    Select,
    Orient,
    Interfere
};
enum class Status : quint8
{
    Ok,
    Invalid,
    Logic,
    Failed
};

// 读写共用字段顺序。图元句柄是 64 位整数，坐标必须保留 double 精度。
template <bool Reading> class Archive
{
public:
    explicit Archive(QByteArray &data) : stream(&data, Reading ? QIODevice::ReadOnly : QIODevice::WriteOnly)
    {
        stream.setByteOrder(QDataStream::LittleEndian);
    }

    template <class... T> void operator()(T &...values)
    {
        (field(values), ...);
        if (stream.status() != QDataStream::Ok)
            throw std::runtime_error("Invalid ODA process message");
    }

    template <class T> T get()
    {
        T value{};
        (*this)(value);
        return value;
    }

private:
    QDataStream stream;

    template <class V, size_t I = 0> void readAlternative(V &v, quint8 index)
    {
        if constexpr (I == std::variant_size_v<V>)
            throw std::runtime_error("Invalid ODA variant");
        else if (index == I)
            v.template emplace<I>();
        else
            readAlternative<V, I + 1>(v, index);
    }

    template <class V> void sequence(V &v)
    {
        quint32 count = quint32(v.size());
        field(count);
        if constexpr (Reading)
        {
            if (count > stream.device()->bytesAvailable())
                throw std::runtime_error("Invalid ODA sequence");
            v.resize(count);
        }
        for (auto &item : v)
            field(item);
    }

    template <class M> void mapping(M &m)
    {
        quint32 count = quint32(m.size());
        field(count);
        if constexpr (Reading)
        {
            if (count > stream.device()->bytesAvailable())
                throw std::runtime_error("Invalid ODA map");
            for (quint32 i = 0; i < count; ++i)
                field(m[get<typename M::key_type>()]);
        }
        else
            for (const auto &[key, value] : m)
                (*this)(key, value);
    }

    // WinBitmap 返回 RGB32。直接传像素，避免鼠标移动时逐帧压缩 PNG。
    template <class Image> void bitmap(Image &image)
    {
        int width = image.width(), height = image.height();
        (*this)(width, height);
        if (width <= 0 || height <= 0 || qint64(width) * height > 64000000)
            throw std::runtime_error("Invalid ODA frame dimensions");
        const int bytes = width * height * 4;
        if constexpr (Reading)
        {
            image = QImage(width, height, QImage::Format_RGB32);
            if (image.isNull() || stream.readRawData(reinterpret_cast<char *>(image.bits()), bytes) != bytes)
                throw std::runtime_error("Incomplete ODA frame");
        }
        else if (image.format() != QImage::Format_RGB32 || stream.writeRawData(reinterpret_cast<const char *>(image.constBits()), bytes) != bytes)
            throw std::runtime_error("Invalid ODA bitmap");
    }

    template <class Value> void field(Value &v)
    {
        using T = std::remove_const_t<Value>;
        if constexpr (std::is_same_v<T, std::wstring> || std::is_same_v<T, std::filesystem::path>)
        {
            if constexpr (Reading)
                v = get<QString>().toStdWString();
            else if constexpr (std::is_same_v<T, std::wstring>)
                stream << QString::fromStdWString(v);
            else
                stream << QString::fromStdWString(v.native());
        }
        else if constexpr (std::is_same_v<T, Point3d> || std::is_same_v<T, Vector3d>)
            (*this)(v.x, v.y, v.z);
        else if constexpr (std::is_same_v<T, ViewAngles>)
            (*this)(v.azimuth, v.elevation);
        else if constexpr (std::is_same_v<T, Line>)
            (*this)(v.start, v.end, v.normal);
        else if constexpr (std::is_same_v<T, Circle>)
            (*this)(v.center, v.radius, v.normal);
        else if constexpr (std::is_same_v<T, Arc>)
            (*this)(v.center, v.radius, v.start, v.sweep, v.normal);
        else if constexpr (std::is_same_v<T, Polyline>)
            (*this)(v.points, v.closed, v.normal, v.bulges, v.widths);
        else if constexpr (std::is_same_v<T, Box>)
            (*this)(v.corner, v.length, v.width, v.height);
        else if constexpr (std::is_same_v<T, Cylinder>)
            (*this)(v.base, v.radius, v.height);
        else if constexpr (std::is_same_v<T, Sphere>)
            (*this)(v.center, v.radius);
        else if constexpr (std::is_same_v<T, Bounds3d>)
            (*this)(v.minimum, v.maximum);
        else if constexpr (std::is_same_v<T, SolidInfo>)
            (*this)(v.extents, v.volume);
        else if constexpr (std::is_same_v<T, std::optional<Bounds3d>> || std::is_same_v<T, std::optional<double>>)
        {
            bool present = v.has_value();
            field(present);
            if constexpr (Reading)
            {
                v.reset();
                if (present)
                    v.emplace();
            }
            if (present)
                field(*v);
        }
        else if constexpr (std::is_same_v<T, AddSolid>)
            (*this)(v.shape, v.layer);
        else if constexpr (std::is_same_v<T, ExtrudeProfile>)
            (*this)(v.profile, v.height, v.layer);
        else if constexpr (std::is_same_v<T, RotateSolid>)
            (*this)(v.handle, v.first, v.second, v.degrees);
        else if constexpr (std::is_same_v<T, CombineSolids>)
            (*this)(v.target, v.tool, v.kind);
        else if constexpr (std::is_same_v<T, TextLabel>)
            (*this)(v.position, v.content, v.height, v.rotation, v.normal);
        else if constexpr (std::is_same_v<T, Dimension>)
            (*this)(v.kind, v.first, v.second, v.location, v.rotation, v.leader, v.normal);
        else if constexpr (std::is_same_v<T, BlockInstance>)
            (*this)(v.name, v.position, v.scale, v.rotation, v.normal);
        else if constexpr (std::is_same_v<T, BlockInfo>)
            (*this)(v.handle, v.origin, v.references, v.attributes);
        else if constexpr (std::is_same_v<T, AddText>)
            (*this)(v.text, v.layer);
        else if constexpr (std::is_same_v<T, SetText>)
            (*this)(v.handle, v.content, v.height, v.rotation);
        else if constexpr (std::is_same_v<T, AddDimension>)
            (*this)(v.dimension, v.layer);
        else if constexpr (std::is_same_v<T, DefineBlock>)
            (*this)(v.name, v.base, v.members);
        else if constexpr (std::is_same_v<T, InsertBlock>)
            (*this)(v.name, v.position, v.scale, v.rotation, v.layer);
        else if constexpr (std::is_same_v<T, RenameBlock>)
            (*this)(v.name, v.newName);
        else if constexpr (std::is_same_v<T, DeleteBlock>)
            field(v.name);
        else if constexpr (std::is_same_v<T, LayerInfo>)
            (*this)(v.locked, v.off, v.frozen);
        else if constexpr (std::is_same_v<T, EntityInfo>)
            (*this)(v.type, v.layer, v.geometry, v.thickness, v.visible);
        else if constexpr (std::is_same_v<T, ModelSnapshot>)
        {
            (*this)(v.insertionUnits, v.currentLayer);
            mapping(v.layers);
            mapping(v.entities);
            mapping(v.blocks);
        }
        else if constexpr (std::is_same_v<T, CreateLayer>)
            field(v.name);
        else if constexpr (std::is_same_v<T, SetLayerFlag>)
            (*this)(v.name, v.flag, v.value);
        else if constexpr (std::is_same_v<T, AddLine>)
            (*this)(v.line, v.layer);
        else if constexpr (std::is_same_v<T, AddCircle>)
            (*this)(v.circle, v.layer);
        else if constexpr (std::is_same_v<T, AddArc>)
            (*this)(v.arc, v.layer);
        else if constexpr (std::is_same_v<T, AddPolyline>)
            (*this)(v.path, v.layer);
        else if constexpr (std::is_same_v<T, ChangeLayer>)
            (*this)(v.handle, v.layer);
        else if constexpr (std::is_same_v<T, SetGeometry>)
            (*this)(v.handle, v.geometry);
        else if constexpr (std::is_same_v<T, CopyEntity>)
            (*this)(v.handle, v.delta, v.base, v.degrees);
        else if constexpr (std::is_same_v<T, MirrorEntity>)
            (*this)(v.handle, v.first, v.second);
        else if constexpr (std::is_same_v<T, MoveEntity>)
            (*this)(v.handle, v.delta);
        else if constexpr (std::is_same_v<T, RotateEntity>)
            (*this)(v.handle, v.base, v.degrees);
        else if constexpr (std::is_same_v<T, OffsetEntity>)
        {
            bool side = v.side.has_value();
            (*this)(v.handle, v.distance, side);
            if (side)
            {
                if constexpr (Reading)
                    v.side.emplace();
                field(*v.side);
            }
        }
        else if constexpr (std::is_same_v<T, TrimEntity>)
            (*this)(v.handle, v.cutters, v.pick);
        else if constexpr (std::is_same_v<T, EraseEntity>)
            field(v.handle);
        else if constexpr (std::is_same_v<T, std::monostate>)
            return;
        else if constexpr (std::is_same_v<T, Primitive> || std::is_same_v<T, Edit> || std::is_same_v<T, decltype(EntityInfo::geometry)> ||
                           std::is_same_v<T, decltype(SetGeometry::geometry)>)
        {
            quint8 index = quint8(v.index());
            field(index);
            if constexpr (Reading)
                readAlternative(v, index);
            std::visit([this](auto &item) { field(item); }, v);
        }
        else if constexpr (std::is_same_v<T, std::vector<Edit>> || std::is_same_v<T, std::vector<EntityInfo>> ||
                           std::is_same_v<T, std::vector<Handle>> || std::is_same_v<T, std::vector<double>> ||
                           std::is_same_v<T, std::vector<Point3d>>)
            sequence(v);
        else if constexpr (std::is_same_v<T, QImage>)
            bitmap(v);
        else if constexpr (Reading)
            stream >> v;
        else
            stream << v;
    }
};

using Reader = Archive<true>;

template <class... T> QByteArray pack(const T &...values)
{
    QByteArray data;
    Archive<false> writer(data);
    writer(values...);
    if (quint32(data.size()) > maxPacket)
        throw std::runtime_error("ODA process message too large");
    return data;
}
} // namespace pythonoda::oda::ipc
