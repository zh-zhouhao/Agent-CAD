#include <agentcad/storage/drawing_source.h>

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <cstdio>

namespace
{
using namespace agentcad::storage;

QString errorName(SourceError code)
{
    switch (code)
    {
    case SourceError::InvalidPath:
        return QStringLiteral("invalid_path");
    case SourceError::NotFound:
        return QStringLiteral("not_found");
    case SourceError::InUse:
        return QStringLiteral("in_use");
    case SourceError::AccessDenied:
        return QStringLiteral("access_denied");
    case SourceError::Truncated:
        return QStringLiteral("truncated");
    case SourceError::InvalidSignature:
        return QStringLiteral("invalid_signature");
    case SourceError::IoFailure:
        return QStringLiteral("io_failure");
    }
    return QStringLiteral("unknown");
}

// JSON 可直接进入验证报告。默认省略客户文件名和完整路径，避免日志泄露项目信息。
int report(QJsonObject fields, int exitCode)
{
    fields.insert(QStringLiteral("scope"), QStringLiteral("source_bytes"));
    const QByteArray json = QJsonDocument(fields).toJson(QJsonDocument::Compact) + '\n';
    if (std::fwrite(json.constData(), 1, json.size(), stdout) != static_cast<size_t>(json.size()) || std::fflush(stdout))
        return 5;
    return exitCode;
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCommandLineParser args;
    args.setApplicationDescription("Inspect a candidate Agent-CAD project or check its original bytes after a round-trip. No model validation.");
    args.addHelpOption();
    args.addPositionalArgument("drawing", "Source path");
    const QCommandLineOption expected("expect", "Expected SHA-256 in hexadecimal", "sha256");
    args.addOption(expected);
    if (!args.parse(app.arguments()))
        return report({{"error", "invalid_arguments"}}, 2);
    if (args.isSet("help"))
        args.showHelp(0);

    const auto digest = args.value(expected).toLower();
    if (args.positionalArguments().size() != 1 || args.values(expected).size() > 1 ||
        (args.isSet(expected) && !QRegularExpression(QStringLiteral("\\A[0-9a-f]{64}\\z")).match(digest).hasMatch()))
        return report({{"error", "invalid_arguments"}}, 2);

    const auto opened = DrawingSource::open(args.positionalArguments().front());
    if (const auto *failure = std::get_if<SourceFailure>(&opened))
        return report({{"error", errorName(failure->code)}, {"win32", static_cast<qint64>(failure->nativeError)}}, 3);

    const auto &info = std::get<0>(opened)->fingerprint();
    const auto actual = QString::fromLatin1(info.sha256.toHex());
    QJsonObject data{{"signature", QString::fromLatin1(info.signature)}, {"bytes", info.byteCount}, {"sha256", actual}};
    if (args.isSet(expected))
    {
        data.insert("matches", digest == actual);
        if (digest != actual)
            return report(data, 4);
    }
    return report(data, 0);
}
