#include <agentcad/storage/drawing_source.h>

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>

namespace agentcad::storage
{
namespace
{
class DrawingSourceTest : public ::testing::Test
{
protected:
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("样图 A.agcad"));

    /// 为每个文件来源用例准备独立的临时图纸路径。
    void SetUp() override
    {
        ASSERT_TRUE(directory.isValid());
    }

    /// 向用例的图纸路径写入指定的测试字节。
    /// @param bytes 要写入的测试文件内容。
    void writeBytes(const QByteArray &bytes)
    {
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write(bytes), bytes.size());
    }
};

// 测试数据只覆盖文件层。无效的模型内容绝不能充当 工程读写通过的证据。
/// 验证大文件以 Unicode 路径打开时会读取末尾字节。
TEST_F(DrawingSourceTest, StreamsLargeUnicodePathWithoutLosingTheTail)
{
    QByteArray data("AGCAD1");
    data.append(QByteArray(2 * 1024 * 1024 + 3, '\0')).append("tail");
    writeBytes(data);
    auto opened = DrawingSource::open(path);
    ASSERT_EQ(opened.index(), 0u);
    const auto &info = std::get<0>(opened)->fingerprint();
    EXPECT_EQ(info.signature, "AGCAD1");
    EXPECT_EQ(info.byteCount, data.size());
    EXPECT_EQ(info.sha256, QCryptographicHash::hash(data, QCryptographicHash::Sha256));
}

/// 验证缺失和空路径在打开时被拒绝，且不会创建文件。
TEST_F(DrawingSourceTest, RejectsMissingAndEmptyPathsWithoutCreatingFiles)
{
    EXPECT_EQ(std::get<SourceFailure>(DrawingSource::open(path)).code, SourceError::NotFound);
    EXPECT_FALSE(QFile::exists(path));
    EXPECT_EQ(std::get<SourceFailure>(DrawingSource::open(QString())).code, SourceError::InvalidPath);
}

/// 验证截断与无关内容被拒绝，失败后释放句柄。
TEST_F(DrawingSourceTest, RejectsTruncatedOrUnrelatedContentAndReleasesHandle)
{
    writeBytes("AGCAD1");
    EXPECT_EQ(std::get<SourceFailure>(DrawingSource::open(path)).code, SourceError::Truncated);
    writeBytes("AGCAx1 invalid");
    EXPECT_EQ(std::get<SourceFailure>(DrawingSource::open(path)).code, SourceError::InvalidSignature);
    EXPECT_TRUE(QFile::remove(path));
}

/// 验证文件可供其他读者共享，写入保护持续到最后一个读者离开。
TEST_F(DrawingSourceTest, AllowsReadersAndBlocksWritesUntilTheLastReaderLeaves)
{
    writeBytes("AGCAD1input");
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

/// 验证已有写入者时返回文件共享冲突。
TEST_F(DrawingSourceTest, ReportsSharingViolationWhenAnotherWriterIsActive)
{
    writeBytes("AGCAD1input");
    QFile writer(path);
    ASSERT_TRUE(writer.open(QIODevice::ReadWrite));
    const auto result = DrawingSource::open(path);
    ASSERT_TRUE(std::holds_alternative<SourceFailure>(result));
    EXPECT_EQ(std::get<SourceFailure>(result).code, SourceError::InUse);
    EXPECT_NE(std::get<SourceFailure>(result).nativeError, 0u);
}
} // namespace
} // namespace agentcad::storage
