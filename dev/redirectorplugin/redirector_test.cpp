// SPDX-License-Identifier: GPL-2.0-or-later
#include "accountinfoaccessinghost.h"
#include "accountinfoaccessor.h"
#include "directmessageaccessor.h"
#include "optionaccessinghost.h"
#include "optionaccessor.h"
#include "psiplugin.h"

#include <QComboBox>
#include <QLineEdit>
#include <QPluginLoader>
#include <QTest>
#include <QWidget>

class Host : public OptionAccessingHost, public AccountInfoAccessingHost, public DirectMessageAccessingHost {
public:
    struct Sent { int account; QString to; QString body; bool encryption; QString id; };
    QList<Sent> sent;
    QMap<QString, QVariant> options;
    bool reject = false;

    void setPluginOption(const QString &key, const QVariant &value) override { options[key] = value; }
    QVariant getPluginOption(const QString &key, const QVariant &value = {}) override { return options.value(key, value); }
    void setGlobalOption(const QString &, const QVariant &) override { }
    QVariant getGlobalOption(const QString &) override { return {}; }
    void addSettingPage(OAH_PluginOptionsTab *) override { }
    void removeSettingPage(OAH_PluginOptionsTab *) override { }

    QString getStatus(int) override { return {}; }
    QString getStatusMessage(int) override { return {}; }
    QString proxyHost(int) override { return {}; }
    int proxyPort(int) override { return 0; }
    QString proxyUser(int) override { return {}; }
    QString proxyPassword(int) override { return {}; }
    QString getJid(int n) override { return n == 0 ? "relay@example.org" : n == 1 ? "other@example.org" : "-1"; }
    QString getId(int n) override { return n == 0 ? "source" : n == 1 ? "other" : "-1"; }
    QString getName(int n) override { return getId(n); }
    QStringList getRoster(int) override { return {}; }
    int findOnlineAccountForContact(const QString &) const override { return -1; }
    QString getPgpKey(int) override { return {}; }
    QMap<QString, QString> getKnownPgpKeys(int) override { return {}; }

    QString normalizeDirectJid(const QString &jid) const override
    {
        const auto value = jid.trimmed();
        return value.contains('@') ? value : QString();
    }
    QString sendDirectMessage(int account, const QString &to, const QString &body, bool encryption) override
    {
        if (reject)
            return {};
        const QString id = QString::number(sent.size() + 1);
        sent.append({account, to, body, encryption, id});
        return id;
    }
};

class RedirectorTest : public QObject {
    Q_OBJECT
private:
    Host host;
    QPluginLoader loader;
    PsiPlugin *plugin = nullptr;
    DirectMessageAccessor *relay = nullptr;

    void receive(int account, const QString &from, const QString &body, const QString &id,
                 bool encrypted = false, const QString &reply = {}, const QString &replyTo = {})
    {
        PluginDirectMessage m;
        m.from = from;
        m.fromBare = from.section('/', 0, 0);
        m.body = body;
        m.id = id;
        m.encrypted = encrypted;
        m.replyId = reply;
        m.replyToBare = replyTo;
        relay->incomingDirectMessage(account, m);
    }

private slots:
    void initTestCase()
    {
        loader.setFileName(qEnvironmentVariable("REDIRECTOR_PLUGIN"));
        auto *object = loader.instance();
        QVERIFY2(object, qPrintable(loader.errorString()));
        plugin = qobject_cast<PsiPlugin *>(object);
        relay = qobject_cast<DirectMessageAccessor *>(object);
        QVERIFY(plugin && relay);
        auto *options = qobject_cast<OptionAccessor *>(object);
        auto *accounts = qobject_cast<AccountInfoAccessor *>(object);
        QVERIFY(options && accounts);
        options->setOptionAccessingHost(&host);
        accounts->setAccountInfoAccessingHost(&host);
        relay->setDirectMessageAccessingHost(&host);
    }

    void init()
    {
        host.sent.clear();
        host.options = {{"source-account", "source"}, {"jid", "trusted@example.org/phone"}};
        host.reject = false;
        QVERIFY(plugin->enable());
    }
    void cleanup() { QVERIFY(plugin->disable()); }

    void routesAndReplies()
    {
        receive(1, "peer@example.org/r", "other account", "wrong");
        QCOMPARE(host.sent.size(), 0);
        receive(0, "peer@example.org/r", QString::fromUtf8("a < b & café"), "one");
        QCOMPARE(host.sent.size(), 1);
        QCOMPARE(host.sent[0].account, 0);
        QCOMPARE(host.sent[0].to, QStringLiteral("trusted@example.org/phone"));
        QVERIFY(host.sent[0].body.endsWith(QString::fromUtf8("a < b & café")));
        const auto token = host.sent[0].body.section('#', 1, 1).section(']', 0, 0);
        QCOMPARE(token.size(), 12);
        receive(0, "peer@example.org/r", "duplicate", "one");
        receive(0, "trusted@example.org/desktop", "#" + token + " unauthorized", "two");
        receive(0, "trusted@example.org/phone", "#" + token + " unknown reply", "three", false, "unknown");
        receive(0, "trusted@example.org/phone", "wrong recipient", "four", false, "1", "other@example.org");
        receive(0, "peer@example.org/r", "[Psi redirect #123456789abc] loop", "five");
        QCOMPARE(host.sent.size(), 1);
        receive(0, "trusted@example.org/phone", "native reply", "six", false, "1", "relay@example.org");
        QCOMPARE(host.sent.size(), 2);
        QCOMPARE(host.sent[1].to, QStringLiteral("peer@example.org"));
        QCOMPARE(host.sent[1].body, QStringLiteral("native reply"));
        receive(0, "trusted@example.org/phone", "#" + token + " legacy\nreply", "seven");
        QCOMPARE(host.sent.size(), 3);
        QCOMPARE(host.sent[2].body, QStringLiteral("legacy\nreply"));
        receive(0, "trusted@example.org/phone", "#" + token + " duplicate", "seven");
        QCOMPARE(host.sent.size(), 3);
    }

    void encryptedRoute()
    {
        host.reject = true;
        receive(0, "peer@example.org/r", "secret", "one", true);
        QCOMPARE(host.sent.size(), 0);
        host.reject = false;
        receive(0, "peer@example.org/r", "secret", "one", true);
        QCOMPARE(host.sent.size(), 1);
        QVERIFY(host.sent[0].encryption);
        receive(0, "trusted@example.org/phone", "plaintext reply", "two", false, "1");
        QCOMPARE(host.sent.size(), 1);
        receive(0, "trusted@example.org/phone", "protected reply", "three", true, "1");
        QCOMPARE(host.sent.size(), 2);
        QVERIFY(host.sent[1].encryption);
    }

    void optionsAndRestart()
    {
        receive(0, "peer@example.org/r", "hello", "one");
        QCOMPARE(host.sent.size(), 1);
        QVERIFY(plugin->disable());
        QVERIFY(plugin->enable());
        receive(0, "trusted@example.org/phone", "old route", "two", false, "1");
        QCOMPARE(host.sent.size(), 1);
        auto *widget = plugin->options();
        QVERIFY(widget);
        auto *account = widget->findChild<QComboBox *>("sourceAccount");
        auto *jid = widget->findChild<QLineEdit *>("le_jid");
        QVERIFY(account && jid);
        account->setCurrentIndex(0);
        plugin->applyOptions();
        delete widget;
        receive(0, "peer@example.org/r", "no account", "three");
        QCOMPARE(host.sent.size(), 1);
        QCOMPARE(host.options.value("source-account").toString(), QString());
    }

    void oldConfigurationIsInactive()
    {
        QVERIFY(plugin->disable());
        host.options.remove("source-account");
        QVERIFY(plugin->enable());
        receive(0, "peer@example.org/r", "not opted in", "one");
        QCOMPARE(host.sent.size(), 0);
    }
};
QTEST_MAIN(RedirectorTest)
#include "redirector_test.moc"
