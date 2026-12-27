/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../skinexport.h"
#include "../../skinpackage.h"
#include "../../contentdownloaderplugin/skindownload.h"

#include <QBuffer>
#include <QDomDocument>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <cstring>
#include <utility>

namespace {
QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QByteArray imageBytes()
{
    QImage image(4, 3, QImage::Format_ARGB32);
    image.fill(Qt::green);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

class Reply final : public QNetworkReply {
public:
    Reply(const QNetworkRequest &request, QByteArray payload, QObject *parent) :
        QNetworkReply(parent), payload_(std::move(payload))
    {
        setRequest(request);
        setUrl(request.url());
        setOperation(QNetworkAccessManager::GetOperation);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        QTimer::singleShot(0, this, [this] {
            if (isFinished())
                return;
            emit readyRead();
            if (!isFinished()) {
                setFinished(true);
                emit finished();
            }
        });
    }
    void abort() override
    {
        if (isFinished())
            return;
        setError(QNetworkReply::OperationCanceledError, QStringLiteral("aborted"));
        setFinished(true);
        emit finished();
    }
    qint64 bytesAvailable() const override
    {
        return payload_.size() - offset_ + QIODevice::bytesAvailable();
    }

protected:
    qint64 readData(char *data, qint64 maximum) override
    {
        const qint64 count = qMin<qint64>(maximum, payload_.size() - offset_);
        if (count <= 0)
            return -1;
        std::memcpy(data, payload_.constData() + offset_, size_t(count));
        offset_ += count;
        return count;
    }
private:
    QByteArray payload_;
    qint64 offset_ = 0;
};

class Network final : public QNetworkAccessManager {
public:
    QHash<QUrl, QByteArray> responses;
protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override
    {
        return new Reply(request, responses.value(request.url()), this);
    }
};
}

class SkinPackageTest : public QObject {
    Q_OBJECT
private slots:
    void exportAndInstall()
    {
        QTemporaryDir source, output, data;
        QVERIFY(source.isValid() && output.isValid() && data.isValid());
        const QDir sourceDir(source.path());
        const QByteArray image = imageBytes();
        QVERIFY(!image.isEmpty());
        QVERIFY(SkinPackage::write(sourceDir, QStringLiteral("images/arrow.png"), image));
        QVERIFY(SkinPackage::write(sourceDir, QStringLiteral("private.txt"), QByteArray("not a skin asset")));
        const QByteArray xml = R"xml(<skin name="Example" author="Author A" version="1" path="C:/example/old">
<options><options.ui.look.css type="QString">A { image: url(C:/example/old/images/arrow.png); }
B { image: url('images/arrow.png'); }</options.ui.look.css></options></skin>)xml";
        const QString sourceFile = sourceDir.filePath(QStringLiteral("example.skn"));
        QVERIFY(SkinPackage::write(sourceDir, QStringLiteral("example.skn"), xml));
        QString directory, error;
        QVERIFY2(SkinExport::exportSkin(sourceFile, image, output.path(), directory, error), qPrintable(error));
        QCOMPARE(readFile(sourceFile), xml);
        QVERIFY(!QFileInfo::exists(QDir(directory).filePath(QStringLiteral("private.txt"))));
        const QByteArray manifest = readFile(QDir(directory).filePath(QStringLiteral("skin-example.skin.json")));
        QVector<SkinPackage::Entry> files;
        QVERIFY(SkinPackage::parse(manifest, files));
        QCOMPARE(int(files.size()), 3);
        const QByteArray exportedSkin = readFile(QDir(directory).filePath(QStringLiteral("skin.skn")));
        QVERIFY(!exportedSkin.contains("C:/example/old"));
        QVERIFY(exportedSkin.contains("$PSI_SKIN_DIR$/images/"));
        QCOMPARE(exportedSkin.count("$PSI_SKIN_DIR$/images/"), 2);
        QVERIFY(!SkinExport::exportSkin(sourceFile, image, output.path(), directory, error));
        QVERIFY(!error.isEmpty());

        const QUrl url(QStringLiteral("https://example.invalid/skin-example/skin-example.skin.json"));
        const QDir exported(QDir(output.path()).filePath(QStringLiteral("skin-example")));
        Network network;
        network.responses.insert(url, manifest);
        for (const auto &file : files)
            network.responses.insert(url.resolved(QUrl(file.path)), readFile(exported.filePath(file.path)));
        bool finished = false;
        QString installError;
        auto *job = new SkinDownload(&network, url, data.path(), [](int, int) {},
            [&](const QString &message) { installError = message; finished = true; }, this);
        job->start();
        QTRY_VERIFY(finished);
        QVERIFY2(installError.isEmpty(), qPrintable(installError));
        QVERIFY(SkinPackage::installed(data.path(), url));
        QCOMPARE(readFile(QDir(data.path()).filePath(QStringLiteral("skins/skin-example/skin.skn"))), exportedSkin);

        // Same size, wrong hash: no directory or installed marker may remain.
        QTemporaryDir corruptData;
        QByteArray corrupt = exportedSkin;
        corrupt[0] = '!';
        network.responses[url.resolved(QUrl(QStringLiteral("skin.skn")))] = corrupt;
        finished = false;
        job = new SkinDownload(&network, url, corruptData.path(), [](int, int) {},
            [&](const QString &message) { installError = message; finished = true; }, this);
        job->start();
        QTRY_VERIFY(finished);
        QVERIFY(!installError.isEmpty());
        QVERIFY(!QFileInfo::exists(QDir(corruptData.path()).filePath(QStringLiteral("skins/skin-example"))));
        QVERIFY(!SkinPackage::installed(corruptData.path(), url));
    }

    void namedAssets()
    {
        const QByteArray hash(64, 'a');
        QVector<SkinPackage::Entry> files;
        const SkinPackage::Entry skin { QStringLiteral("NativeMac_tt.skn"), 10, hash };
        const SkinPackage::Entry image { QStringLiteral("images/g_toolbutton/g_tb_close.png"), 10, hash };
        QVERIFY(SkinPackage::parse(SkinPackage::manifest({skin, image,
            {QStringLiteral("NativeMac_tt.png"), 10, hash}}), files));
        for (const auto *bad : { "other.skn", "other.png", "images/../bad.png", "images/CON.png",
                                 "images/a//b.png", "images/a%2fb.png", "images/a.png?b", "images/a.skn",
                                 "images/G_toolbutton/g_tb_close.png", "images/x.png\n" }) {
            QVERIFY2(!SkinPackage::parse(SkinPackage::manifest({skin, image,
                {QString::fromLatin1(bad), 10, hash}}), files), bad);
        }
        const QString wrong = QStringLiteral("images/") + QString(64, QLatin1Char('b')) + QStringLiteral(".png");
        QVERIFY(!SkinPackage::parse(SkinPackage::manifest({skin, {wrong, 10, hash}}), files));
    }

    void rejectsMissingAndInvalidFiles()
    {
        QTemporaryDir source, output;
        const QDir dir(source.path());
        const QByteArray xml = R"xml(<skin name="Example" path="C:/old"><options>
<options.ui.look.css type="QString">A { image: url(C:/old/missing.png); }</options.ui.look.css>
</options></skin>)xml";
        QVERIFY(SkinPackage::write(dir, QStringLiteral("example.skn"), xml));
        QString exported, error;
        QVERIFY(!SkinExport::exportSkin(dir.filePath(QStringLiteral("example.skn")), {}, output.path(), exported, error));
        QVERIFY(!error.isEmpty());
        QVERIFY(QDir(output.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty());
        QVector<SkinPackage::Entry> files;
        const QByteArray hash(64, 'a');
        QVERIFY(!SkinPackage::parse(SkinPackage::manifest({{QStringLiteral("../skin.skn"), 10, hash}}), files));
        QVERIFY(!SkinPackage::parse(SkinPackage::manifest({{QStringLiteral("skin.skn"), 10, hash},
            {QStringLiteral("skin.skn"), 10, hash}}), files));
        QVERIFY(!SkinPackage::parse(SkinPackage::manifest({{QStringLiteral("skin.skn"), SkinPackage::MaxBytes + 1, hash}}), files));
        QVERIFY(!SkinPackage::parse(SkinPackage::manifest({{QStringLiteral("skin.png"), 10, hash}}), files));
        QVERIFY(SkinPackage::parse(SkinPackage::manifest({{QStringLiteral("skin.skn"), 10, hash}}), files));
    }
};

QTEST_GUILESS_MAIN(SkinPackageTest)
#include "skinpackagetest.moc"
