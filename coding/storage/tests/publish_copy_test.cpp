#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <agentcad/storage/publish_copy.h>

namespace agentcad::storage
{
namespace
{
/// 向暂存文件写入发布测试使用的固定内容。
/// @param path 暂存文件路径。
void writeBytes(const QString &path)
{
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    ASSERT_EQ(file.write("content"), 7);
}

/// 验证发布时原生工程与 STEP 扩展名不可互换。
TEST(PublishCopy, NativeProjectAndStepCannotBeInterchanged)
{
    QTemporaryDir dir;
    const auto file = dir.filePath("板.agcad");
    // 生成带工程文件头的测试暂存内容。
    // 参数 path 为发布接口提供的暂存路径。
    const auto write = [](const QString &path)
    {
        QFile output(path);
        ASSERT_TRUE(output.open(QIODevice::WriteOnly));
        ASSERT_EQ(output.write("AGCAD1data"), 10);
    };
    // 提供空校验，使测试集中检查发布后的文件内容。
    // 参数 未使用的暂存路径。
    const auto verify = [](const QString &) {};
    EXPECT_THROW(publishNewDrawing(dir.filePath("板.step"), write, verify, FileFormat::Project), PublishError);
    EXPECT_THROW(publishNewDrawing(file, write, verify, FileFormat::Step), PublishError);
    publishWorkingDrawing(file, write, verify, nullptr);
    EXPECT_EQ(DrawingSource::open(file, FileFormat::Project).index(), 0u);
    EXPECT_EQ(std::get<SourceFailure>(DrawingSource::open(file, FileFormat::Step)).code, SourceError::InvalidSignature);
}

/// 验证暂存文件关闭并重开校验后，目标才对外可见。
TEST(PublishCopy, VerifiesClosedFileBeforeItBecomesVisible)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto target = dir.filePath(QStringLiteral("副本 A.AGCAD"));
    publishNewDrawing(target, writeBytes,
                      // 校验暂存文件包含预期内容，并确认这一步尚未创建目标文件。
                      // 参数 path 为用于校验的暂存路径。
                      [&](const QString &path)
                      {
                          EXPECT_FALSE(QFile::exists(target));
                          QFile file(path);
                          ASSERT_TRUE(file.open(QIODevice::ReadOnly));
                          EXPECT_EQ(file.readAll(), "content");
                      });
    EXPECT_TRUE(QFile::exists(target));
}

/// 验证发布前目标若被另一个创建者占用，其内容不会被覆盖。
TEST(PublishCopy, RejectsConcurrentCreationWithoutChangingWinner)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto target = dir.filePath(QStringLiteral("race.agcad"));
    // 在暂存文件校验阶段创建同名目标，复现发布前目标刚被占用的时序。
    // 参数 未使用的暂存路径。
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

/// 验证写入或校验失败时会清理暂存文件。
TEST(PublishCopy, CleansStagingOnWriteOrVerificationFailure)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto target = dir.filePath(QStringLiteral("bad.agcad"));
    // 抛出异常，模拟写入或校验阶段失败。
    // 参数 未使用的暂存路径。
    auto fail = [](const QString &) { throw std::logic_error("rejected"); };
    EXPECT_THROW(publishNewDrawing(target, fail, fail), std::logic_error);
    EXPECT_THROW(publishNewDrawing(target, writeBytes, fail), std::logic_error);
    // 模拟写入回调直接返回，用于检查缺少暂存文件的错误路径。
    // 参数 未使用的暂存路径。
    EXPECT_THROW(publishNewDrawing(target, [](const QString &) {}, fail), PublishError);
    EXPECT_TRUE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty());
}

/// 生成写入指定字节的测试回调。
/// @param bytes 要由回调写入的文件内容。
auto writer(QByteArray bytes)
{
    // 将测试字节写到只允许新建的暂存文件。
    // 参数 path 为要写入的暂存路径。
    return [bytes](const QString &path)
    {
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        ASSERT_EQ(file.write(bytes), bytes.size());
    };
}

/// 读取文件字节供测试断言。
/// @param path 要读取的文件路径。
QByteArray contents(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

/// 验证暂存写入或重开校验异常时保留原工作图。
TEST(PublishWorking, MidWriteFailureAndVerificationErrorNeverReplaceWorkingFile)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto file = dir.filePath("不可丢失.agcad");
    // 提供空校验，供写入失败用例传入发布接口。
    // 参数 未使用的暂存路径。
    const auto verify = [](const QString &) {};
    const auto saved = publishWorkingDrawing(file, writer("AGCAD1source"), verify, nullptr);
    // 写下部分内容后模拟磁盘空间不足。
    // 参数 path 为待写入的暂存路径。
    auto failWrite = [](const QString &path)
    {
        writer("AGCAD1partial")(path);
        throw PublishError("simulated disk full", 112);
    };
    // 模拟暂存工程重开时出现模型差异。
    // 参数 未使用的暂存路径。
    const auto failCheck = [](const QString &) { throw std::runtime_error("model mismatch"); };
    EXPECT_THROW(publishWorkingDrawing(file, failWrite, verify, &saved.baseline), PublishError);
    EXPECT_THROW(publishWorkingDrawing(file, writer("AGCAD1wrong"), failCheck, &saved.baseline), std::runtime_error);
    EXPECT_EQ(contents(file), "AGCAD1source");
    EXPECT_EQ(QDir(dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).size(), 1);
    const auto updated = publishWorkingDrawing(file, writer("AGCAD1next"), verify, &saved.baseline);
    EXPECT_EQ(contents(updated.backup), "AGCAD1source");
}

/// 验证备份保存原有字节，并拒绝使用失效的保存基线。
TEST(PublishWorking, BacksUpExactBytesAndRejectsStaleRevision)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto file = dir.filePath("部件.agcad");
    // 直接通过暂存校验，让测试集中检查目标文件的并发修改。
    // 参数 未使用的暂存路径。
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

/// 验证同字节替换、外部修改及只读状态均能阻止继续保存。
TEST(PublishWorking, RefusesConcurrentEditSameByteReplacementAndReadOnly)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto file = dir.filePath("safe.agcad");
    const auto write = writer("AGCAD1test");
    // 直接通过暂存校验，供并发修改用例建立初始图纸。
    // 参数 未使用的暂存路径。
    auto verify = [](const QString &) {};
    const auto initial = publishWorkingDrawing(file, write, verify, nullptr);
    // 沿用初始版本基线尝试覆盖工作图，并为发布前的并发操作留出注入点。
    // 参数 step 为发布校验阶段调用的测试回调。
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
    // 在校验阶段追加外部内容，模拟另一写入者修改现有文件。
    // 参数 未使用的暂存路径。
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
