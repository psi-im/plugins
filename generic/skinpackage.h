/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SKINPACKAGE_H
#define SKINPACKAGE_H

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QUrl>
#include <QVector>

namespace SkinPackage {
constexpr qint64 MaxBytes = 32 * 1024 * 1024;
constexpr int MaxFiles = 512;
constexpr qint64 MaxManifestBytes = 256 * 1024;

struct Entry {
    QString path;
    qint64 size;
    QByteArray sha256;
};

inline QString slug(const QString &name)
{
    QString result = name.toLower();
    result.replace(QRegularExpression(QStringLiteral("[^a-z0-9_-]+")), QStringLiteral("-"));
    return QStringLiteral("skin-") + result.left(64);
}

inline QString id(const QUrl &url)
{
    static const QRegularExpression rx(QStringLiteral("^(skin-[a-z0-9_-]{0,64})\\.skin\\.json$"));
    const auto match = rx.match(url.fileName());
    return url.scheme() == QLatin1String("https") && !url.host().isEmpty() && match.hasMatch() && match.capturedLength() == url.fileName().size()
        ? match.captured(1) : QString();
}

inline bool validPath(const QString &path)
{
    // Allow one image subdirectory for grouped assets such as Native Mac buttons.
    // Keep every component portable, including on Windows.
    static const QRegularExpression rx(QStringLiteral(
        R"(\A(?:[a-zA-Z0-9_-]{1,64}\.(?:skn|png)|images/(?:[a-zA-Z0-9_-]{1,64}/)?[a-zA-Z0-9_-]{1,64}\.(?:png|jpg|jpeg|gif|bmp|webp|svg|ico|xpm))\z)"));
    static const QRegularExpression device(QStringLiteral(R"((?:^|/)(?:con|prn|aux|nul|com[0-9]|lpt[0-9])(?=[./]))"),
                                           QRegularExpression::CaseInsensitiveOption);
    return rx.match(path).hasMatch() && !device.match(path).hasMatch();
}

inline QByteArray digest(const QByteArray &bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

inline QByteArray manifest(const QVector<Entry> &files)
{
    QJsonArray array;
    for (const auto &file : files)
        array.append(QJsonObject { { QStringLiteral("path"), file.path },
                                   { QStringLiteral("size"), double(file.size) },
                                   { QStringLiteral("sha256"), QString::fromLatin1(file.sha256) } });
    return QJsonDocument(QJsonObject { { QStringLiteral("version"), 1 },
                                         { QStringLiteral("files"), array } }).toJson(QJsonDocument::Indented);
}

inline bool parse(const QByteArray &bytes, QVector<Entry> &files)
{
    files.clear();
    if (bytes.size() > MaxManifestBytes)
        return false;
    QJsonParseError error;
    const auto root = QJsonDocument::fromJson(bytes, &error).object();
    if (error.error != QJsonParseError::NoError || root.value(QStringLiteral("version")).toInt() != 1)
        return false;
    const QJsonArray items = root.value(QStringLiteral("files")).toArray();
    if (items.isEmpty() || items.size() > MaxFiles)
        return false;
    static const QRegularExpression hashRx(QStringLiteral("^[0-9a-f]{64}$"));
    QSet<QString> seen;
    QString skin, preview;
    qint64 total = 0;
    QVector<Entry> result;
    for (const auto &item : items) {
        const QJsonObject entry = item.toObject();
        const QString path = entry.value(QStringLiteral("path")).toString();
        const auto sizeValue = entry.value(QStringLiteral("size"));
        const double size = sizeValue.toDouble(-1);
        const QString hash = entry.value(QStringLiteral("sha256")).toString();
        const QString key = path.toLower();
        if (!validPath(path) || seen.contains(key) || hash.size() != 64 || !hashRx.match(hash).hasMatch()
            || size <= 0 || size > MaxBytes - total || size != double(qint64(size)))
            return false;
        const QString base = QFileInfo(path).completeBaseName();
        if (path.startsWith(QLatin1String("images/"))) {
            // Preserve the name check for content-addressed exports.
            if (hashRx.match(base).hasMatch() && base != hash)
                return false;
        } else if (path.endsWith(QLatin1String(".skn"))) {
            if (!skin.isEmpty())
                return false;
            skin = base;
        } else {
            if (!preview.isEmpty())
                return false;
            preview = base;
        }
        seen.insert(key);
        total += qint64(size);
        result.append({ path, qint64(size), hash.toLatin1() });
    }
    if (skin.isEmpty() || (!preview.isEmpty() && preview != skin))
        return false;
    files = result;
    return true;
}

inline bool installed(const QString &dataDir, const QUrl &url)
{
    const QString packageId = id(url);
    if (packageId.isEmpty())
        return false;
    QDir dir(QDir(dataDir).filePath(QStringLiteral("skins/") + packageId));
    QFile file(dir.filePath(url.fileName()));
    QVector<Entry> entries;
    if (!file.open(QIODevice::ReadOnly) || !parse(file.read(MaxManifestBytes + 1), entries))
        return false;
    for (const auto &entry : entries) {
        const QFileInfo info(dir.filePath(entry.path));
        if (!info.isFile() || info.size() != entry.size)
            return false;
    }
    return true;
}

inline bool write(const QDir &dir, const QString &path, const QByteArray &bytes)
{
    const QString target = dir.filePath(path);
    if (!QDir().mkpath(QFileInfo(target).absolutePath()))
        return false;
    QFile file(target);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        && file.write(bytes) == bytes.size() && file.flush();
}
}
#endif
