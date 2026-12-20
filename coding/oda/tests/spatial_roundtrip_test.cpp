#include "../src/runtime_state.h"

#include <DbBlockTableRecord.h>
#include <DbCircle.h>
#include <DbLayerTable.h>
#include <DbLayerTableRecord.h>
#include <DbLine.h>
#include <QDir>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <pythonoda/oda/viewport.h>
#include <pythonoda/storage/drawing_source.h>

namespace pythonoda::oda
{
namespace
{
// 测试夹具直接调用 SDK 产生首版 UI 不允许新建的空间实体，不向产品开放三维写入口。
Handle createSpatialInput(const QString &path, OdDb::DwgVersion version)
{
    detail::RuntimeState host;
    auto db = host.services.createDatabase(true, OdDb::kMetric);
    Handle target = 0;
    {
        OdDbLayerTablePtr layers = db->getLayerTableId().safeOpenObject(OdDb::kForWrite);
        auto locked = OdDbLayerTableRecord::createObject();
        locked->setName(OD_T("Locked"));
        layers->add(locked);
        locked->setIsLocked(true);
        OdDbBlockTableRecordPtr model = db->getModelSpaceId().safeOpenObject(OdDb::kForWrite);
        auto line = OdDbLine::createObject();
        line->setDatabaseDefaults(db);
        line->setStartPoint(OdGePoint3d(0, 0, 0));
        line->setEndPoint(OdGePoint3d(100, 0, 0));
        model->appendOdDbEntity(line);
        target = line->handle();
        auto slope = OdDbLine::createObject();
        slope->setDatabaseDefaults(db);
        slope->setStartPoint(OdGePoint3d(2, 5, -8));
        slope->setEndPoint(OdGePoint3d(34, 31, 17));
        model->appendOdDbEntity(slope);
        auto circle = OdDbCircle::createObject();
        circle->setDatabaseDefaults(db);
        circle->setNormal(OdGeVector3d(0, 0.6, 0.8));
        circle->setCenter(OdGePoint3d(60, 28, 20));
        circle->setRadius(7.25);
        circle->setThickness(2.5);
        model->appendOdDbEntity(circle);
    }
    db->writeFile(OdString(QDir::toNativeSeparators(path).toStdWString().c_str()), OdDb::kDwg, version);
    return target;
}

class SpatialRoundTrip : public ::testing::TestWithParam<OdDb::DwgVersion>
{
};

TEST_P(SpatialRoundTrip, PreservesVersionNormalElevationAndSlopedLine)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto input = dir.filePath("混合空间.dwg");
    const auto output = dir.filePath("改层后.dwg");
    const auto target = detail::invokeSdk([&] { return createSpatialInput(input, GetParam()); });
    Runtime runtime;
    auto source = storage::DrawingSource::open(input);
    ASSERT_EQ(source.index(), 0u);
    auto doc = Drawing::open(runtime, input.toStdWString());
    auto expected = doc->snapshot();
    ASSERT_EQ(expected.entities.size(), 3u);
    bool foundCircle = false;
    bool foundSlope = false;
    for (const auto &[id, entity] : expected.entities)
    {
        if (const auto *circle = std::get_if<Circle>(&entity.geometry))
        {
            EXPECT_NEAR(circle->center.z, 20, 1e-9);
            EXPECT_NEAR(circle->normal.y, 0.6, 1e-9);
            EXPECT_NEAR(circle->normal.z, 0.8, 1e-9);
            EXPECT_NEAR(entity.thickness, 2.5, 1e-9);
            EXPECT_THROW(doc->apply({SetGeometry{id, Circle{{0, 0}, 4}}}), std::invalid_argument);
            foundCircle = true;
        }
        if (id != target && std::holds_alternative<Line>(entity.geometry))
        {
            const auto &line = std::get<Line>(entity.geometry);
            EXPECT_NEAR(line.start.z, -8, 1e-9);
            EXPECT_NEAR(line.end.z, 17, 1e-9);
            EXPECT_THROW(doc->apply({SetGeometry{id, Line{{0, 0}, {1, 1}}}}), std::invalid_argument);
            foundSlope = true;
        }
    }
    EXPECT_TRUE(foundCircle && foundSlope);
    EXPECT_THROW(doc->apply({ChangeLayer{target, L"Locked"}}), std::invalid_argument);
    doc->apply({CreateLayer{L"检查"}, ChangeLayer{target, L"检查"}});
    expected.layers[L"检查"] = {};
    expected.entities.at(target).layer = L"检查";
    doc->saveCopy(output.toStdWString());
    doc.reset();
    auto reopened = Drawing::open(runtime, output.toStdWString());
    EXPECT_EQ(firstDifference(expected, reopened->snapshot()), "");
    auto copy = storage::DrawingSource::open(output);
    ASSERT_EQ(copy.index(), 0u);
    EXPECT_EQ(std::get<0>(source)->fingerprint().signature, std::get<0>(copy)->fingerprint().signature);
    Viewport view(*reopened);
    view.resize(640, 480);
    view.fit();
    ASSERT_FALSE(view.render().isNull());
    const auto pixel = view.project({50, 0}).toPoint();
    const auto hits = view.select(pixel - QPoint(4, 4), pixel + QPoint(4, 4), true);
    EXPECT_NE(std::find(hits.begin(), hits.end(), target), hits.end());
}

INSTANTIATE_TEST_SUITE_P(Dwg, SpatialRoundTrip, ::testing::Values(OdDb::vAC24, OdDb::vAC27, OdDb::vAC32));
} // namespace
} // namespace pythonoda::oda
