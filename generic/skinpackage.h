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
    // Fixed, portable names; no directory traversal, aliases, or arbitrary
    // file types. Content hashes also make duplicate image assets reusable.
    static const QRegularExpression rx(
        QStringLiteral("^images/[0-9a-f]{64}\\.(png|jpg|jpeg|gif|bmp|webp|svg|ico|xpm)$"));
    const auto match = rx.match(path);
    return path == QLatin1String("skin.skn") || path == QLatin1String("skin.png")
        || (match.hasMatch() && match.capturedLength() == path.size());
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
    qint64 total = 0;
    QVector<Entry> result;
    for (const auto &item : items) {
        const QJsonObject entry = item.toObject();
        const QString path = entry.value(QStringLiteral("path")).toString();
        const auto sizeValue = entry.value(QStringLiteral("size"));
        const double size = sizeValue.toDouble(-1);
        const QString hash = entry.value(QStringLiteral("sha256")).toString();
        if (!validPath(path) || seen.contains(path) || hash.size() != 64 || !hashRx.match(hash).hasMatch()
            || size <= 0 || size > MaxBytes - total || size != double(qint64(size)))
            return false;
        if (path.startsWith(QLatin1String("images/")) && QFileInfo(path).completeBaseName() != hash)
            return false;
        seen.insert(path);
        total += qint64(size);
        result.append({ path, qint64(size), hash.toLatin1() });
    }
    if (!seen.contains(QStringLiteral("skin.skn")))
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
