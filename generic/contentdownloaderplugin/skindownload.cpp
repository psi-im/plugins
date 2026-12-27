/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "skindownload.h"

#include <QDomDocument>
#include <QNetworkAccessManager>
#include <utility>
#include <QNetworkReply>
#include <QNetworkRequest>

SkinDownload::SkinDownload(QNetworkAccessManager *manager, const QUrl &url, const QString &dataDir,
                           Progress progress, Finished finished, QObject *parent) :
    QObject(parent), manager_(manager), url_(url), root_(QDir(dataDir).filePath(QStringLiteral("skins"))),
    id_(SkinPackage::id(url)), progress_(std::move(progress)), finished_(std::move(finished))
{
}

void SkinDownload::start()
{
    if (id_.isEmpty() || !QDir().mkpath(root_.absolutePath())) {
        finish(tr("Could not prepare the skin installation."));
        return;
    }
    if (QFileInfo::exists(root_.filePath(id_)) || QFileInfo(root_.filePath(id_)).isSymLink()) {
        finish(tr("The destination skin directory already exists: %1").arg(root_.filePath(id_)));
        return;
    }
    stage_.reset(new QTemporaryDir(root_.filePath(QStringLiteral(".skin-install-XXXXXX"))));
    if (!stage_->isValid()) {
        finish(stage_->errorString());
        return;
    }
    fetch(url_, SkinPackage::MaxManifestBytes, [this](QByteArray bytes) {
        if (!SkinPackage::parse(bytes, files_)) {
            finish(tr("The skin package manifest is invalid."));
            return;
        }
        manifest_ = std::move(bytes);
        next();
    });
}

void SkinDownload::fetch(const QUrl &url, qint64 limit, std::function<void(QByteArray)> received)
{
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "Content Downloader Plugin (Psi)");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = manager_->get(request);
    reply->setReadBufferSize(64 * 1024);
    // Accumulate only the declared amount (plus one byte to detect excess).
    // An oversized or truncated response never reaches the installation stage.
    auto bytes = std::make_shared<QByteArray>();
    const auto read = [reply, bytes, limit] {
        bytes->append(reply->read(qMax<qint64>(0, limit + 1 - bytes->size())));
        if (bytes->size() > limit)
            reply->abort();
    };
    connect(reply, &QNetworkReply::readyRead, this, read);
    connect(reply, &QNetworkReply::finished, this, [this, reply, bytes, limit, received] {
        // Do not call abort again from the finished signal.
        if (bytes->size() <= limit)
            bytes->append(reply->read(qMax<qint64>(0, limit + 1 - bytes->size())));
        const auto networkError = reply->error();
        const QString error = reply->errorString();
        reply->deleteLater();
        if (bytes->size() > limit) {
            finish(tr("A skin package file exceeds its declared size."));
            return;
        }
        if (networkError != QNetworkReply::NoError) {
            finish(error);
            return;
        }
        received(std::move(*bytes));
    });
    // If the form closes during a transfer, stop its outstanding reply.
    connect(this, &QObject::destroyed, reply, &QNetworkReply::abort);
}

void SkinDownload::next()
{
    progress_(next_, files_.size());
    if (next_ == files_.size()) {
        // Only a verified complete skin becomes visible to the skins plugin.
        const QDir dir(stage_->path());
        if (!SkinPackage::write(dir, url_.fileName(), manifest_)
            || !root_.rename(QFileInfo(dir.path()).fileName(), id_)) {
            finish(tr("Could not install the skin in %1.").arg(root_.filePath(id_)));
            return;
        }
        stage_->setAutoRemove(false);
        finish({});
        return;
    }

    const auto entry = files_.at(next_);
    fetch(url_.resolved(QUrl(entry.path)), entry.size, [this, entry](QByteArray bytes) {
        if (bytes.size() != entry.size || SkinPackage::digest(bytes) != entry.sha256) {
            finish(tr("Skin package file failed its integrity check: %1").arg(entry.path));
            return;
        }
        if (entry.path.endsWith(QLatin1String(".skn"))) {
            QDomDocument doc;
            if (!doc.setContent(bytes) || doc.documentElement().tagName() != QLatin1String("skin")
                || doc.documentElement().firstChildElement(QStringLiteral("options")).isNull()) {
                finish(tr("The downloaded skin is not valid."));
                return;
            }
        }
        if (!SkinPackage::write(QDir(stage_->path()), entry.path, bytes)) {
            finish(tr("Could not write skin package file: %1").arg(entry.path));
            return;
        }
        ++next_;
        next();
    });
}

void SkinDownload::finish(const QString &error)
{
    stage_.reset();
    auto finished = std::move(finished_);
    deleteLater();
    if (finished)
        finished(error);
}
