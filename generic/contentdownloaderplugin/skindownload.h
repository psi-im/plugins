/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SKINDOWNLOAD_H
#define SKINDOWNLOAD_H

#include "../skinpackage.h"
#include <QObject>
#include <QTemporaryDir>
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

class SkinDownload final : public QObject {
public:
    using Finished = std::function<void(const QString &error)>;
    using Progress = std::function<void(int completed, int total)>;

    SkinDownload(QNetworkAccessManager *manager, const QUrl &url, const QString &dataDir,
                 Progress progress, Finished finished, QObject *parent);
    void start();

private:
    void fetch(const QUrl &url, qint64 limit, std::function<void(QByteArray)> received);
    void next();
    void finish(const QString &error);

    QNetworkAccessManager *manager_;
    QUrl url_;
    QDir root_;
    QString id_;
    Progress progress_;
    Finished finished_;
    std::unique_ptr<QTemporaryDir> stage_;
    QByteArray manifest_;
    QVector<SkinPackage::Entry> files_;
    int next_ = 0;
};
#endif
