/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "skinexport.h"
#include "../skinpackage.h"

#include <QBuffer>
#include <QDomDocument>
#include <QImageReader>
#include <QObject>
#include <QHash>
#include <QTemporaryDir>

namespace {
const QString portableRoot = QStringLiteral("$PSI_SKIN_DIR$");

bool imageExtension(const QString &extension)
{
    static const QStringList types { QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("gif"), QStringLiteral("bmp"), QStringLiteral("webp"), QStringLiteral("svg"),
        QStringLiteral("ico"), QStringLiteral("xpm") };
    return types.contains(extension);
}

class Exporter {
public:
    Exporter(const QString &source, const QDir &stage) :
        sourceDir(QFileInfo(source).absolutePath()), stage(stage) {}

    bool add(const QString &path, const QByteArray &bytes)
    {
        if (!SkinPackage::validPath(path) || bytes.isEmpty() || bytes.size() > SkinPackage::MaxBytes - total
            || entries.size() >= SkinPackage::MaxFiles) {
            error = QObject::tr("The skin package exceeds its size or file count limit.");
            return false;
        }
        if (!SkinPackage::write(stage, path, bytes)) {
            error = QObject::tr("Could not write %1.").arg(path);
            return false;
        }
        entries.append({path, bytes.size(), SkinPackage::digest(bytes)});
        total += bytes.size();
        return true;
    }

    // Copy only explicitly referenced images, never a whole profile directory.
    // A legacy skin's recorded absolute root may name a different computer.
    bool asset(QString reference, QString &portable)
    {
        reference = reference.trimmed();
        reference.replace(QLatin1Char('\\'), QLatin1Char('/'));
        if (reference.startsWith(QLatin1String(":/")) || reference.startsWith(QLatin1String("qrc:/"))) {
            portable = reference;
            return true;
        }
        if (reference.startsWith(QLatin1String("file:"), Qt::CaseInsensitive))
            reference = QDir::fromNativeSeparators(QUrl(reference).toLocalFile());
        if (!oldRoot.isEmpty() && reference.startsWith(oldRoot + QLatin1Char('/')))
            reference = sourceDir.filePath(reference.mid(oldRoot.size() + 1));
        else if (QDir::isRelativePath(reference))
            reference = sourceDir.filePath(reference);

        const QFileInfo info(reference);
        const QString extension = info.suffix().toLower();
        if (!imageExtension(extension) || !info.isFile() || info.isSymLink()
            || info.size() <= 0 || info.size() > SkinPackage::MaxBytes) {
            error = QObject::tr("Missing or unsupported skin image: %1").arg(reference);
            return false;
        }
        const QString canonical = info.canonicalFilePath();
        if (canonical.isEmpty()) {
            error = QObject::tr("Could not resolve skin image: %1").arg(reference);
            return false;
        }
        const auto cached = copied.constFind(canonical);
        if (cached != copied.constEnd()) {
            portable = portableRoot + QLatin1Char('/') + cached.value();
            return true;
        }
        QFile file(canonical);
        if (!file.open(QIODevice::ReadOnly)) {
            error = file.errorString();
            return false;
        }
        const QByteArray bytes = file.read(SkinPackage::MaxBytes + 1);
        QBuffer buffer;
        buffer.setData(bytes);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        if (bytes.size() != info.size() || bytes.size() > SkinPackage::MaxBytes || !reader.canRead()) {
            error = QObject::tr("Could not read skin image: %1").arg(reference);
            return false;
        }
        const QString path = QStringLiteral("images/") + QString::fromLatin1(SkinPackage::digest(bytes))
            + QLatin1Char('.') + extension;
        if (!stage.exists(path) && !add(path, bytes))
            return false;
        copied.insert(canonical, path);
        portable = portableRoot + QLatin1Char('/') + path;
        return true;
    }

    bool rewrite(QString &value)
    {
        static const QRegularExpression urlRx(
            QStringLiteral(R"rx(url\(\s*(?:"([^"]*)"|'([^']*)'|([^)]*))\s*\))rx"),
            QRegularExpression::CaseInsensitiveOption);
        auto matches = urlRx.globalMatch(value);
        QString result;
        int consumed = 0;
        bool found = false;
        while (matches.hasNext()) {
            const auto match = matches.next();
            QString reference;
            for (int i = 1; i <= 3; ++i)
                if (match.capturedStart(i) >= 0) {
                    reference = match.captured(i).trimmed();
                    break;
                }
            QString portable;
            if (reference.isEmpty()) {
                portable = reference;
            } else if (!asset(reference, portable))
                return false;
            result += value.mid(consumed, match.capturedStart() - consumed);
            result += QStringLiteral("url(\"") + portable + QStringLiteral("\")");
            consumed = match.capturedEnd();
            found = true;
        }
        if (found) {
            result += value.mid(consumed);
            value = result;
        } else if (imageExtension(QFileInfo(value.trimmed()).suffix().toLower())) {
            // Some appearance options store a filename instead of a CSS URL.
            QString portable;
            if (!asset(value, portable))
                return false;
            value = portable;
        }
        if (!oldRoot.isEmpty() && value.contains(oldRoot + QLatin1Char('/'))) {
            error = QObject::tr("The skin contains an unsupported path reference: %1").arg(oldRoot);
            return false;
        }
        return true;
    }

    QString oldRoot;
    QString error;
    QVector<SkinPackage::Entry> entries;
private:
    QDir sourceDir;
    QDir stage;
    QHash<QString, QString> copied;
    qint64 total = 0;
};
}

bool SkinExport::exportSkin(const QString &source, const QByteArray &previewPng, const QString &parentDirectory,
                            QString &exportedDirectory, QString &error)
{
    exportedDirectory.clear();
    error.clear();
    QFile input(source);
    QDomDocument doc;
    if (!input.open(QIODevice::ReadOnly) || input.size() > SkinPackage::MaxBytes || !doc.setContent(&input)
        || doc.documentElement().tagName() != QLatin1String("skin")
        || doc.documentElement().firstChildElement(QStringLiteral("options")).isNull()) {
        error = QObject::tr("The selected skin is not valid.");
        return false;
    }
    input.close();
    QDir parent(parentDirectory);
    const QString id = SkinPackage::slug(QFileInfo(source).completeBaseName());
    const QString destination = parent.filePath(id);
    if (QFileInfo::exists(destination) || QFileInfo(destination).isSymLink()) {
        error = QObject::tr("The export directory already exists: %1").arg(destination);
        return false;
    }
    QTemporaryDir temp(parent.filePath(QStringLiteral(".skin-export-XXXXXX")));
    if (!temp.isValid()) {
        error = temp.errorString();
        return false;
    }
    QDir stage(temp.path());
    Exporter exporter(source, stage);
    QDomElement skin = doc.documentElement();
    exporter.oldRoot = skin.attribute(QStringLiteral("path"));
    exporter.oldRoot.replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (exporter.oldRoot.endsWith(QLatin1Char('/')))
        exporter.oldRoot.chop(1);
    const QDomElement options = skin.firstChildElement(QStringLiteral("options"));
    for (QDomElement option = options.firstChildElement(); !option.isNull(); option = option.nextSiblingElement()) {
        if (option.attribute(QStringLiteral("type")) != QLatin1String("QString"))
            continue;
        const QString oldValue = option.text();
        QString value = oldValue;
        if (!exporter.rewrite(value)) {
            error = exporter.error;
            return false;
        }
        if (value != oldValue) {
            while (!option.firstChild().isNull())
                option.removeChild(option.firstChild());
            option.appendChild(doc.createTextNode(value));
        }
    }
    skin.setAttribute(QStringLiteral("path"), portableRoot);
    if (!exporter.add(QStringLiteral("skin.skn"), doc.toByteArray(4))
        || (!previewPng.isEmpty() && !exporter.add(QStringLiteral("skin.png"), previewPng))) {
        error = exporter.error;
        return false;
    }

    // The catalog description can be linked directly from content.list.
    QString html = QStringLiteral("<html><body><h2>%1</h2><p>%2 — %3</p>")
        .arg(skin.attribute(QStringLiteral("name")).toHtmlEscaped(),
             skin.attribute(QStringLiteral("author")).toHtmlEscaped(),
             skin.attribute(QStringLiteral("version")).toHtmlEscaped());
    if (!previewPng.isEmpty())
        html += QStringLiteral("<img src=\"skin.png\"/>");
    html += QStringLiteral("</body></html>");
    const QByteArray manifest = SkinPackage::manifest(exporter.entries);
    if (manifest.size() > SkinPackage::MaxManifestBytes
        || !SkinPackage::write(stage, id + QStringLiteral(".skin.json"), manifest)
        || !SkinPackage::write(stage, QStringLiteral("preview.html"), html.toUtf8())
        || !parent.rename(QFileInfo(temp.path()).fileName(), id)) {
        error = QObject::tr("Could not publish the exported skin directory.");
        return false;
    }
    temp.setAutoRemove(false);
    exportedDirectory = destination;
    return true;
}
