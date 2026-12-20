#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <pythonoda/storage/publish_copy.h>

namespace pythonoda::storage
{
namespace
{
void writeBytes(const QString &path)
{
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    ASSERT_EQ(file.write("content"), 7);
}

TEST(PublishCopy, VerifiesClosedFileBeforeItBecomesVisible)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto target = dir.filePath(QStringLiteral("副本 A.DWG"));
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
    const auto target = dir.filePath(QStringLiteral("race.dwg"));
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
    const auto target = dir.filePath(QStringLiteral("bad.dwg"));
    auto fail = [](const QString &) { throw std::logic_error("rejected"); };
    EXPECT_THROW(publishNewDrawing(target, fail, fail), std::logic_error);
    EXPECT_THROW(publishNewDrawing(target, writeBytes, fail), std::logic_error);
    EXPECT_THROW(publishNewDrawing(target, [](const QString &) {}, fail), PublishError);
    EXPECT_TRUE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty());
}
} // namespace
} // namespace pythonoda::storage
