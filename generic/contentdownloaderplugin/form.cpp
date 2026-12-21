/*
 * form.cpp - options widget of Content Downloader Plugin
 * Copyright (C) 2010  Ivan Romanov <drizt@land.ru>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.     See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <QAuthenticator>
#include <QDebug>
#include <QDomDocument>
#include <QFile>
#include <QMessageBox>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QNetworkProxyFactory>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTextDocument>
#include <QUrl>

#include "applicationinfoaccessinghost.h"
#include "cditemmodel.h"
#include "contentitem.h"
#include "form.h"
#include "skindownload.h"
#include "ui_form.h"

#define LIST_URL "https://raw.githubusercontent.com/psi-im/contentdownloader/master/content.list"

Form::Form(QWidget *parent) : QWidget(parent), ui(new Ui::Form), listUrl_(LIST_URL)
{
    ui->setupUi(this);
    ui->progressBar->hide();
    nam_ = new QNetworkAccessManager(this);

    CDItemModel *model = new CDItemModel(this);
    ui->treeView->setModel(model);

    connect(ui->treeView->selectionModel(), &QItemSelectionModel::currentChanged, this, &Form::modelSelectionChanged);
    connect(model, &CDItemModel::dataChanged, this, [this]() { modelSelectedItem(); });
    connect(ui->btnLoadList, &QPushButton::clicked, this, &Form::onBtnLoadListClicked);
    connect(ui->btnInstall, &QPushButton::clicked, this, &Form::onBtnInstallClicked);
    ui->widgetContent->hide();
}

Form::~Form()
{
    delete skinDownload_;
    toDownload_.clear();
    delete ui;
}

void Form::setDataDir(const QString &path)
{
    dataDir_           = path;
    CDItemModel *model = static_cast<CDItemModel *>(ui->treeView->model());
    model->setDataDir(path);
}

void Form::setCacheDir(const QString &path)
{
    // Create directory for caching if not exist
    tmpDir_ = QDir::toNativeSeparators(QString("%1/tmp-contentdownloader").arg(path));

    QDir dir(tmpDir_);
    if (!dir.exists()) {
        dir.mkpath(".");
    }

    // Setup disk cache
    QNetworkDiskCache *diskCache = new QNetworkDiskCache(this);
    diskCache->setCacheDirectory(dir.path());
    nam_->setCache(diskCache);
}

void Form::setResourcesDir(const QString &path)
{
    CDItemModel *model = static_cast<CDItemModel *>(ui->treeView->model());
    model->setResourcesDir(path);
}

void Form::setPsiOption(OptionAccessingHost *host) { psiOptions_ = host; }

void Form::setProxy(const QNetworkProxy &proxy)
{
    if (!proxy.hostName().isEmpty()) {
        nam_->setProxy(proxy);
    }
}

void Form::onBtnInstallClicked()
{
    if (installing_ || toDownload_.isEmpty())
        return;
    installing_ = true;
    ui->treeView->setEnabled(false);
    ui->btnLoadList->setEnabled(false);
    startDownload();
}

void Form::onBtnLoadListClicked()
{
    ui->btnLoadList->setEnabled(false);
    toDownload_.clear();
    ui->btnInstall->setEnabled(false);
    QString         url(LIST_URL);
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "Content Downloader Plugin (Psi)");
    QNetworkReply *reply = nam_->get(request);

    // State of progress
    connect(reply, &QNetworkReply::downloadProgress, this, &Form::downloadContentProgress);

    // Content list have beign downloaded
    connect(reply, &QNetworkReply::finished, this, &Form::downloadContentListFinished);

    ui->progressBar->show();
    ui->progressBar->setFormat(url.section(QDir::separator(), -1) + " %v Kb (%p%)");
    ui->progressBar->setMaximum(int(reply->size()));
}

void Form::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    switch (e->type()) {
    case QEvent::LanguageChange:
        ui->retranslateUi(this);
        break;
    default:
        break;
    }
}

void Form::parseContentList(const QString &text)
{
    CDItemModel *model    = static_cast<CDItemModel *>(ui->treeView->model());
    int          position = 0;

    QStringList        list;
    QRegularExpression rx("\\[([^\\]]*)\\]([^\\[]*)");

    while (position < text.length()) {
        auto match = rx.match(text, position);
        if (!match.hasMatch()) {
            break;
        }

        QString group;
        QString name;
        QString url;
        QString html;

        group = match.captured(1);
        list  = match.captured(2).split("\n", Qt::SkipEmptyParts);
        for (int i = list.size() - 1; i >= 0; i--) {
            QString left, right;
            left  = list[i].section("=", 0, 0).trimmed();
            right = list[i].section("=", 1, 1).trimmed();
            if (left == "name") {
                name = right;
            } else if (left == "url") {
                url = right;
            } else if (left == "html") {
                html = right;
            }
        }
        position = match.capturedEnd();
        if (name.isEmpty() || group.isEmpty()) {
            continue;
        }

        model->addRecord(group, name, url, html);
    }
}

void Form::downloadContentListProgress(qint64 bytesReceived, qint64 bytesTotal)
{
    ui->progressBar->setMaximum(int(bytesTotal / 1024));
    ui->progressBar->setValue(int(bytesReceived / 1024));
}

void Form::downloadContentListFinished()
{
    QNetworkReply *reply = static_cast<QNetworkReply *>(sender());
    ui->progressBar->hide();

    // Occurs erros
    if (reply->error() != QNetworkReply::NoError) {
        qDebug() << "Content Downloader Plugin:" << reply->errorString();
        ui->progressBar->hide();
        ui->btnInstall->setEnabled(false);
        reply->close();
        return;
    }

    // No error
    ui->widgetContent->show();
    ui->widgetLoadList->hide();
    parseContentList(reply->readAll());
    reply->close();
    ui->btnInstall->setEnabled(false);
    CDItemModel *model = static_cast<CDItemModel *>(ui->treeView->model());
    model->update();
    ui->treeView->reset();
}

void Form::downloadContentProgress(qint64 bytesReceived, qint64 bytesTotal)
{
    ui->progressBar->setMaximum(int(bytesTotal / 1024));
    ui->progressBar->setValue(int(bytesReceived / 1024));
}

void Form::downloadContentFinished()
{
    QNetworkReply *reply = static_cast<QNetworkReply *>(sender());

    // Occurs erros
    if (reply->error() != QNetworkReply::NoError) {
        qDebug() << "Content Downloader Plugin:" << reply->errorString();

        ui->progressBar->hide();
        reply->close();
        toDownload_.removeFirst();
        startDownload();
        return;
    }

    // No error
    ContentItem *item     = toDownload_.first();
    QString      filename = item->url().section("/", -1);
    toDownload_.removeFirst();
    if (filename.endsWith(".jisp", Qt::CaseInsensitive)) {
        QDir dir(QDir::toNativeSeparators(QString("%1/%2").arg(dataDir_, item->group())));

        if (!dir.exists()) {
            dir.mkpath(".");
        }

        QString fullFileName = QDir::toNativeSeparators(QString("%1/%2").arg(dir.absolutePath(), filename));

        QFile fd(fullFileName);

        if (!fd.open(QIODevice::WriteOnly) || fd.write(reply->readAll()) == -1) {
            qDebug() << "Content Downloader Plugin:" << fd.errorString() << fullFileName;
        }

        fd.close();
        CDItemModel *model = static_cast<CDItemModel *>(ui->treeView->model());
        model->update();
    }

    reply->close();
    startDownload();
}

void Form::downloadHtmlFinished()
{
    auto *reply = static_cast<QNetworkReply *>(sender());
    reply->deleteLater();
    if (reply != replyLastHtml_)
        return;
    replyLastHtml_ = nullptr;
    if (reply->error() != QNetworkReply::NoError) {
        qDebug() << "Content Downloader Plugin:" << reply->errorString();
        return;
    }

    const QString html = QString::fromUtf8(reply->readAll());
    QDomDocument doc;
    if (!doc.setContent(html)) {
        // Catalog previews are XML-compatible HTML. Do not let a malformed
        // remote description load arbitrary local image sources.
        ui->textEdit->setPlainText(tr("Invalid content preview."));
        return;
    }
    const auto images = doc.elementsByTagName(QStringLiteral("img"));
    for (int i = 0; i < images.size(); ++i) {
        QDomElement element = images.at(i).toElement();
        const QUrl url = reply->url().resolved(QUrl(element.attribute(QStringLiteral("src"))));
        // Every preview gets its own resource keys, even when packages use
        // the same filenames (such as skin.png).
        const QUrl resource(QStringLiteral("psi-content-preview:/%1/%2").arg(previewGeneration_).arg(i));
        element.setAttribute(QStringLiteral("src"), resource.toString());
        if (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))
            continue;
        QNetworkRequest request(url);
        request.setRawHeader("User-Agent", "Content Downloader Plugin (Psi)");
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
        auto *imageReply = nam_->get(request);
        imageReply->setProperty("previewGeneration", QVariant::fromValue(previewGeneration_));
        imageReply->setProperty("previewResource", resource);
        connect(imageReply, &QNetworkReply::finished, this, &Form::downloadImgFinished);
    }
    ui->textEdit->setHtml(doc.toString());
}

void Form::downloadImgFinished()
{
    auto *reply = static_cast<QNetworkReply *>(sender());
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError
        || reply->property("previewGeneration").toULongLong() != previewGeneration_)
        return;
    const QImage image = QImage::fromData(reply->readAll());
    if (image.isNull())
        return;
    auto *document = ui->textEdit->document();
    document->addResource(QTextDocument::ImageResource, reply->property("previewResource").toUrl(), image);
    document->markContentsDirty(0, document->characterCount());
}

void Form::startDownload()
{
    if (toDownload_.isEmpty()) {
        installing_ = false;
        ui->treeView->setEnabled(true);
        ui->btnLoadList->setEnabled(true);
        ui->progressBar->hide();
        modelSelectedItem();
        return;
    }

    ui->btnInstall->setEnabled(false);
    const QUrl url(toDownload_.first()->url());
    if (!SkinPackage::id(url).isEmpty() &&
        (toDownload_.first()->group() == QLatin1String("skins") ||
         toDownload_.first()->group().startsWith(QLatin1String("skins/")))) {
        const QString name = toDownload_.first()->name();
        ui->progressBar->show();
        ui->progressBar->setRange(0, 0);
        ui->progressBar->setFormat(name + QStringLiteral(" %v/%m"));
        skinDownload_ = new SkinDownload(nam_, url, dataDir_,
            [this](int done, int total) {
                ui->progressBar->setRange(0, total);
                ui->progressBar->setValue(done);
            },
            [this](const QString &error) {
                skinDownload_ = nullptr;
                toDownload_.removeFirst();
                if (error.isEmpty()) {
                    auto *model = static_cast<CDItemModel *>(ui->treeView->model());
                    model->update();
                } else {
                    QMessageBox::warning(this, tr("Install Skin"), error);
                }
                startDownload();
            }, this);
        skinDownload_->start();
        return;
    }
    QNetworkRequest request;
    request.setUrl(url);
    request.setRawHeader("User-Agent", "Content Downloader Plugin (Psi)");
    QNetworkReply *reply = nam_->get(request);

    // State of progress
    connect(reply, &QNetworkReply::downloadProgress, this, &Form::downloadContentProgress);

    // Content list have beign downloaded
    connect(reply, &QNetworkReply::finished, this, &Form::downloadContentFinished);

    ui->progressBar->show();
    ui->progressBar->setFormat(toDownload_.first()->url().section("/", -1) + " %v Kb (%p%)");
    ui->progressBar->setMaximum(int(reply->size()));
}

void Form::modelSelectionChanged(const QModelIndex &current, const QModelIndex &previous)
{
    Q_UNUSED(previous);

    ++previewGeneration_;
    if (replyLastHtml_) {
        auto *previousReply = replyLastHtml_;
        replyLastHtml_ = nullptr;
        previousReply->abort();
    }
    ContentItem *item = static_cast<ContentItem *>(current.internalPointer());
    ui->textEdit->setHtml("");
    if (!item)
        return;
    QUrl url(item->html());

    if (url.scheme() == QLatin1String("https") || url.scheme() == QLatin1String("http")) {
        QNetworkRequest request(url);
        request.setRawHeader("User-Agent", "Content Downloader Plugin (Psi)");
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
        replyLastHtml_ = nam_->get(request);

        // Content list have beign downloaded
        connect(replyLastHtml_, &QNetworkReply::finished, this, &Form::downloadHtmlFinished);
    }
}

void Form::modelSelectedItem()
{
    if (installing_)
        return;
    CDItemModel *model = static_cast<CDItemModel *>(ui->treeView->model());
    toDownload_        = model->getToInstall();

    if (toDownload_.isEmpty()) {
        ui->btnInstall->setEnabled(false);
    } else {
        ui->btnInstall->setEnabled(true);
    }
}
