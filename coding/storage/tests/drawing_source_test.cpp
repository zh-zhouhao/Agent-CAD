#include <pythonoda/storage/drawing_source.h>

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>

namespace pythonoda::storage
{
namespace
{
class DrawingSourceTest : public ::testing::Test
{
protected:
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("样图 A.dwg"));

    void SetUp() override
    {
        ASSERT_TRUE(directory.isValid());
    }

    void writeBytes(const QByteArray &bytes)
    {
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write(bytes), bytes.size());
    }
};

// 测试数据只覆盖文件层。无效的模型内容绝不能充当 DWG 读写通过的证据。
TEST_F(DrawingSourceTest, StreamsLargeUnicodePathWithoutLosingTheTail)
{
    QByteArray data("AC1032");
    data.append(QByteArray(2 * 1024 * 1024 + 3, '\0')).append("tail");
    writeBytes(data);
    auto opened = DrawingSource::open(path);
    ASSERT_EQ(opened.index(), 0u);
    const auto &info = std::get<0>(opened)->fingerprint();
    EXPECT_EQ(info.signature, "AC1032");
    EXPECT_EQ(info.byteCount, data.size());
    EXPECT_EQ(info.sha256, QCryptographicHash::hash(data, QCryptographicHash::Sha256));
}

TEST_F(DrawingSourceTest, RejectsMissingAndEmptyPathsWithoutCreatingFiles)
{
    EXPECT_EQ(std::get<SourceFailure>(DrawingSource::open(path)).code, SourceError::NotFound);
    EXPECT_FALSE(QFile::exists(path));
    EXPECT_EQ(std::get<SourceFailure>(DrawingSource::open(QString())).code, SourceError::InvalidPath);
}

TEST_F(DrawingSourceTest, RejectsTruncatedOrUnrelatedContentAndReleasesHandle)
{
    writeBytes("AC1032");
    EXPECT_EQ(std::get<SourceFailure>(DrawingSource::open(path)).code, SourceError::Truncated);
    writeBytes("AC10x2 invalid");
    EXPECT_EQ(std::get<SourceFailure>(DrawingSource::open(path)).code, SourceError::InvalidSignature);
    EXPECT_TRUE(QFile::remove(path));
}

TEST_F(DrawingSourceTest, AllowsReadersAndBlocksWritesUntilTheLastReaderLeaves)
{
    writeBytes("AC1032input");
    QFile writer(path);
    {
        auto first = DrawingSource::open(path);
        ASSERT_EQ(first.index(), 0u);
        auto second = DrawingSource::open(path);
        ASSERT_EQ(second.index(), 0u);
        std::get<0>(first).reset();
        EXPECT_FALSE(writer.open(QIODevice::ReadWrite));
        EXPECT_FALSE(QFile::remove(path));
    }
    EXPECT_TRUE(writer.open(QIODevice::ReadWrite));
}

TEST_F(DrawingSourceTest, ReportsSharingViolationWhenAnotherWriterIsActive)
{
    writeBytes("AC1032input");
    QFile writer(path);
    ASSERT_TRUE(writer.open(QIODevice::ReadWrite));
    const auto result = DrawingSource::open(path);
    ASSERT_TRUE(std::holds_alternative<SourceFailure>(result));
    EXPECT_EQ(std::get<SourceFailure>(result).code, SourceError::InUse);
    EXPECT_NE(std::get<SourceFailure>(result).nativeError, 0u);
}
} // namespace
} // namespace pythonoda::storage
