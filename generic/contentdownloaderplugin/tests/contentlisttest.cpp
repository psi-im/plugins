// SPDX-License-Identifier: GPL-2.0-or-later
#include "../form.h"
#include "../cditemmodel.h"
#include <QLabel>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QTreeView>

class ContentListTest : public QObject {
    Q_OBJECT
    QTcpServer server;
    QTemporaryDir dir;
    QByteArray response, request;
    int requests = 0;

    void open(Form &form)
    {
        form.listUrl_ = QStringLiteral("http://127.0.0.1:%1/content.list").arg(server.serverPort());
        form.setCacheDir(dir.path());
        form.setDataDir(dir.path());
        form.setResourcesDir(dir.path());
        form.show();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(dir.isValid());
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, this, [this] {
            auto *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                request += socket->readAll();
                if (!request.endsWith("\r\n\r\n"))
                    return;
                ++requests;
                socket->write("HTTP/1.1 " + response);
                socket->disconnectFromHost();
            });
        });
    }

    void deferredUpdate()
    {
        Form form;
        const QString oldList = QStringLiteral("[skins]\nname = Black\nurl = https://example.org/skin-black.skin.json\n");
        QVERIFY(form.acceptList(oldList));
        auto *model = form.findChild<QTreeView *>()->model();
        const auto index = model->index(0, 0, model->index(0, 0));
        QVERIFY(model->setData(index, Qt::Checked, Qt::CheckStateRole));
        QCOMPARE(form.toDownload_.size(), 1);
        form.installing_ = true;
        QVERIFY(form.acceptList(QStringLiteral("[skins]\nname = Blue\nurl = https://example.org/skin-blue.skin.json\n")));
        QCOMPARE(form.toDownload_.first()->name(), QStringLiteral("Black"));
        QCOMPARE(index.data().toString(), QStringLiteral("Black"));
        form.toDownload_.clear();
        form.startDownload();
        QCOMPARE(model->index(0, 0, model->index(0, 0)).data().toString(), QStringLiteral("Blue"));
        QVERIFY(form.toDownload_.isEmpty());
    }

    void refresh()
    {
        const QByteArray entry = "[skins]\nname = Black\nurl = https://example.org/skin-black.skin.json\n";
        response = "200 OK\r\nETag: \"v1\"\r\nConnection: close\r\n\r\n" + entry;
        {
            Form first;
            open(first);
            QTRY_VERIFY(!first.refreshing_);
            QCOMPARE(requests, 1);
            QCOMPARE(first.listText_.toUtf8(), entry);
        }

        Form form;
        open(form);
        QVERIFY(!form.refreshing_);
        QCOMPARE(requests, 1);
        auto *view = form.findChild<QTreeView *>();
        auto *model = view->model();
        auto group = model->index(0, 0);
        auto black = model->index(0, 0, group);
        QCOMPARE(black.data().toString(), QStringLiteral("Black"));
        view->expand(group);
        view->setCurrentIndex(black);
        QVERIFY(model->setData(black, Qt::Checked, Qt::CheckStateRole));

        form.hide();
        form.checkedAt_ -= 301;
        request.clear();
        response = "304 Not Modified\r\nConnection: close\r\n\r\n";
        form.show();
        QVERIFY(form.refreshing_);
        QTRY_VERIFY(!form.refreshing_);
        QVERIFY(request.toLower().contains("if-none-match: \"v1\""));
        QCOMPARE(requests, 2);
        QCOMPARE(view->currentIndex(), black);
        QVERIFY(!form.findChild<QLabel *>("listStatus")->isVisible());

        auto *button = form.findChild<QToolButton *>("btnLoadList");
        response = "200 OK\r\nETag: \"v2\"\r\nConnection: close\r\n\r\n"
                   "[skins]\nname = Blue\nurl = https://example.org/skin-blue.skin.json\n" + entry;
        button->click();
        QTRY_VERIFY(!form.refreshing_);
        QCOMPARE(requests, 3);
        group = model->index(0, 0);
        QVERIFY(view->isExpanded(group));
        QCOMPARE(model->rowCount(group), 2);
        QCOMPARE(view->currentIndex(), model->index(1, 0, group));
        QCOMPARE(view->currentIndex().data(Qt::CheckStateRole).toInt(), int(Qt::Checked));
        QCOMPARE(form.toDownload_.size(), 1);
        QCOMPARE(form.toDownload_.first()->name(), QStringLiteral("Black"));

        response = "200 OK\r\nConnection: close\r\n\r\n<html>error</html>";
        button->click();
        QTRY_VERIFY(!form.refreshing_);
        QCOMPARE(form.etag_, QByteArray("\"v2\""));
        QCOMPARE(model->rowCount(group), 2);
        QVERIFY(button->isEnabled());
        server.close();
        button->click();
        QTRY_VERIFY(!form.refreshing_);
        QVERIFY(form.findChild<QLabel *>("listStatus")->isVisible());
        QCOMPARE(form.toDownload_.size(), 1);
        Form offline;
        open(offline);
        QCOMPARE(offline.listText_, form.listText_);
        QCOMPARE(offline.etag_, form.etag_);
    }
};

QTEST_MAIN(ContentListTest)
#include "contentlisttest.moc"
