#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <agentcad/storage/publish_copy.h>

namespace agentcad::storage
{
namespace
{
void writeBytes(const QString &path)
{
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    ASSERT_EQ(file.write("content"), 7);
}

TEST(PublishCopy, NativeProjectAndStepCannotBeInterchanged)
{
    QTemporaryDir dir;
    const auto file = dir.filePath("板.agcad");
    const auto write = [](const QString &path)
    {
        QFile output(path);
        ASSERT_TRUE(output.open(QIODevice::WriteOnly));
        ASSERT_EQ(output.write("AGCAD1data"), 10);
    };
    const auto verify = [](const QString &) {};
    EXPECT_THROW(publishNewDrawing(dir.filePath("板.step"), write, verify, FileFormat::Project), PublishError);
    EXPECT_THROW(publishNewDrawing(file, write, verify, FileFormat::Step), PublishError);
    publishWorkingDrawing(file, write, verify, nullptr, FileFormat::Project);
    EXPECT_EQ(DrawingSource::open(file, FileFormat::Project).index(), 0u);
    EXPECT_EQ(std::get<SourceFailure>(DrawingSource::open(file, FileFormat::Step)).code, SourceError::InvalidSignature);
}

TEST(PublishCopy, VerifiesClosedFileBeforeItBecomesVisible)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto target = dir.filePath(QStringLiteral("副本 A.AGCAD"));
    publishNewDrawing(target, writeBytes,
                      [&](const QString &path)
                      {
                          EXPECT_FALSE(QFile::exists(target));
                          QFile file(path);
                          ASSERT_TRUE(file.open(QIODevice::ReadOnly));
                          EXPECT_EQ(file.readAll(), "content");
                      });
    EXPECT_TRUE(QFile::exists(target));
}

TEST(PublishCopy, RejectsConcurrentCreationWithoutChangingWinner)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto target = dir.filePath(QStringLiteral("race.agcad"));
    const auto race = [&](const QString &)
    {
        QFile file(target);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        ASSERT_EQ(file.write("winner"), 6);
    };
    EXPECT_THROW(publishNewDrawing(target, writeBytes, race), PublishError);
    EXPECT_THROW(publishNewDrawing(target, writeBytes, race), PublishError);
    QFile file(target);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), "winner");
}

TEST(PublishCopy, CleansStagingOnWriteOrVerificationFailure)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto target = dir.filePath(QStringLiteral("bad.agcad"));
    auto fail = [](const QString &) { throw std::logic_error("rejected"); };
    EXPECT_THROW(publishNewDrawing(target, fail, fail), std::logic_error);
    EXPECT_THROW(publishNewDrawing(target, writeBytes, fail), std::logic_error);
    EXPECT_THROW(publishNewDrawing(target, [](const QString &) {}, fail), PublishError);
    EXPECT_TRUE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty());
}

auto writer(QByteArray bytes)
{
    return [bytes](const QString &path)
    {
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        ASSERT_EQ(file.write(bytes), bytes.size());
    };
}

QByteArray contents(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

TEST(PublishWorking, MidWriteFailureAndVerificationErrorNeverReplaceWorkingFile)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto file = dir.filePath("不可丢失.agcad");
    const auto verify = [](const QString &) {};
    const auto saved = publishWorkingDrawing(file, writer("AGCAD1source"), verify, nullptr);
    auto failWrite = [](const QString &path)
    {
        writer("AGCAD1partial")(path);
        throw PublishError("simulated disk full", 112);
    };
    const auto failCheck = [](const QString &) { throw std::runtime_error("model mismatch"); };
    EXPECT_THROW(publishWorkingDrawing(file, failWrite, verify, &saved.baseline), PublishError);
    EXPECT_THROW(publishWorkingDrawing(file, writer("AGCAD1wrong"), failCheck, &saved.baseline), std::runtime_error);
    EXPECT_EQ(contents(file), "AGCAD1source");
    EXPECT_EQ(QDir(dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).size(), 1);
    const auto updated = publishWorkingDrawing(file, writer("AGCAD1next"), verify, &saved.baseline);
    EXPECT_EQ(contents(updated.backup), "AGCAD1source");
}

TEST(PublishWorking, BacksUpExactBytesAndRejectsStaleRevision)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto file = dir.filePath("部件.agcad");
    auto verify = [](const QString &) {};
    const auto first = publishWorkingDrawing(file, writer("AGCAD1old"), verify, nullptr);
    EXPECT_TRUE(first.backup.isEmpty());
    auto second = publishWorkingDrawing(file, writer("AGCAD1new"), verify, &first.baseline);
    EXPECT_EQ(contents(second.backup), "AGCAD1old");
    EXPECT_EQ(contents(file), "AGCAD1new");
    EXPECT_THROW(publishWorkingDrawing(file, writer("AGCAD1bad"), verify, &first.baseline), PublishError);
    EXPECT_EQ(contents(file), "AGCAD1new");
    auto third = publishWorkingDrawing(file, writer("AGCAD1third"), verify, &second.baseline);
    EXPECT_EQ(contents(third.backup), "AGCAD1new");
    EXPECT_EQ(contents(second.backup), "AGCAD1old");
}

TEST(PublishWorking, RefusesConcurrentEditSameByteReplacementAndReadOnly)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto file = dir.filePath("safe.agcad");
    const auto write = writer("AGCAD1test");
    auto verify = [](const QString &) {};
    const auto initial = publishWorkingDrawing(file, write, verify, nullptr);
    auto attempt = [&](DrawingStep step) { publishWorkingDrawing(file, writer("AGCAD1overwrite"), step, &initial.baseline); };
    ASSERT_TRUE(QFile::setPermissions(file, QFile::ReadOwner));
    EXPECT_THROW(attempt(verify), PublishError);
    ASSERT_TRUE(QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner));
    {
        auto reader = DrawingSource::open(file);
        ASSERT_TRUE(std::holds_alternative<std::unique_ptr<DrawingSource>>(reader));
        EXPECT_THROW(attempt(verify), PublishError);
        EXPECT_EQ(contents(file), "AGCAD1test");
    }
    auto race = [&](const QString &)
    {
        QFile other(file);
        ASSERT_TRUE(other.open(QIODevice::Append));
        ASSERT_EQ(other.write("external"), 8);
    };
    EXPECT_THROW(attempt(race), PublishError);
    EXPECT_EQ(contents(file), "AGCAD1testexternal");
    ASSERT_TRUE(QFile::rename(file, file + ".moved"));
    write(file);
    EXPECT_THROW(attempt(verify), PublishError);
    EXPECT_EQ(contents(file), "AGCAD1test");
}
} // namespace
} // namespace agentcad::storage
