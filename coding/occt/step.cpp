#include "model.h"
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
#include <TopExp_Explorer.hxx>
#include <fstream>

namespace pythonoda::oda::occt
{
Model readStep(const QString &path, Handle &next)
{
    // 使用宽路径打开流，避免转换为本地代码页时丢失中文文件名。
    std::ifstream in(std::filesystem::path(path.toStdWString()), std::ios::binary);
    STEPControl_Reader reader;
    if (!in || reader.ReadStream("model.step", in) != IFSelect_RetDone)
        throw std::runtime_error("无法读取 STEP 文件");
    const int roots = reader.NbRootsForTransfer();
    if (roots <= 0 || reader.TransferRoots() != roots)
        throw std::runtime_error("STEP 根对象未能全部转换，请检查原文件");
    Model model;
    // 根装配已由 OCCT 展开位置。首版将各实例转换为独立实体，不把孤立面、线误作实体。
    for (TopExp_Explorer it(reader.OneShape(), TopAbs_SOLID); it.More(); it.Next())
    {
        const auto id = next++;
        const auto &shape = it.Current();
        model.data.entities.emplace(id, EntityInfo{L"3DSOLID", L"0", measure(shape)});
        model.shapes.emplace(id, shape);
    }
    if (model.shapes.empty())
        throw std::runtime_error("STEP 中没有可导入的封闭实体");
    return model;
}

void writeStep(const QString &path, const Model &model)
{
    if (model.shapes.empty())
        throw std::invalid_argument("当前工程没有可导出的实体");
    STEPControl_Writer writer;
    for (const auto &[id, shape] : model.shapes)
        if (writer.Transfer(shape, STEPControl_AsIs) != IFSelect_RetDone)
            throw std::runtime_error("STEP 实体转换失败");
    std::ofstream out(std::filesystem::path(path.toStdWString()), std::ios::binary);
    if (!out || writer.WriteStream(out) != IFSelect_RetDone || !out.flush())
        throw std::runtime_error("STEP 写入失败");
}
} // namespace pythonoda::oda::occt
