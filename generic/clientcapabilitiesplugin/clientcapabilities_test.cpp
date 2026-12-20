// SPDX-License-Identifier: GPL-2.0-or-later

#include "accountinfoaccessinghost.h"
#include "accountinfoaccessor.h"
#include "contactcapabilitiesaccessor.h"
#include "contactinfoaccessinghost.h"
#include "contactinfoaccessor.h"
#include "menuaccessor.h"
#include "psiplugin.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPluginLoader>
#include <QPointer>
#include <QPushButton>
#include <QTreeWidget>
#include <QtTest>

class FakeHost : public ContactCapabilitiesAccessingHost, public ContactInfoAccessingHost, public AccountInfoAccessingHost {
public:
    QStringList resourceCalls;
    mutable QStringList capsCalls;
    QMap<QString, QStringList> caps;
    QMap<int, QString> ids { { 1, QStringLiteral("account-a") }, { 2, QStringLiteral("account-b") } };

    QString key(int account, const QString &jid) const { return QString::number(account) + QLatin1Char(':') + jid; }

    bool contactCapabilities(int account, const QString &jid, QStringList &features) const override
    {
        const auto k = key(account, jid);
        capsCalls.append(k);
        const auto it = caps.constFind(k);
        if (it == caps.cend()) {
            features.clear();
            return false;
        }
        features = it.value();
        return true;
    }

    QStringList resources(int account, const QString &jid) override
    {
        resourceCalls.append(key(account, jid));
        if (account == 1)
            return { QStringLiteral("mobile"), QStringLiteral("desktop"), QStringLiteral("unknown") };
        return { QStringLiteral("desktop") };
    }

    bool isSelf(int, const QString &) override { return false; }
    bool isAgent(int, const QString &) override { return false; }
    bool inList(int, const QString &) override { return true; }
    bool isPrivate(int, const QString &) override { return false; }
    bool isConference(int, const QString &) override { return false; }
    QString name(int, const QString &) override { return {}; }
    QString status(int, const QString &) override { return {}; }
    QString statusMessage(int, const QString &) override { return {}; }
    QString realJid(int, const QString &) override { return QStringLiteral("must-not-be-used@example.org"); }
    QString mucNick(int, const QString &) override { return {}; }
    QStringList mucNicks(int, const QString &) override { return {}; }
    bool hasCaps(int, const QString &, const QStringList &) override { return false; }

    QString getStatus(int) override { return {}; }
    QString getStatusMessage(int) override { return {}; }
    QString proxyHost(int) override { return {}; }
    int proxyPort(int) override { return 0; }
    QString proxyUser(int) override { return {}; }
    QString proxyPassword(int) override { return {}; }
    QString getJid(int account) override { return ids.value(account) + QStringLiteral("@example.org"); }
    QString getId(int account) override { return ids.value(account, QStringLiteral("-1")); }
    QString getName(int account) override { return ids.value(account); }
    QStringList getRoster(int) override { return {}; }
    int findOnlineAccountForContact(const QString &) const override { return -1; }
    QString getPgpKey(int) override { return {}; }
    QMap<QString, QString> getKnownPgpKeys(int) override { return {}; }
};

class ClientCapabilitiesTest : public QObject {
    Q_OBJECT

    static QDialog *dialog()
    {
        for (auto *widget : QApplication::topLevelWidgets()) {
            if (widget->objectName() == QLatin1String("clientCapabilitiesDialog"))
                return qobject_cast<QDialog *>(widget);
        }
        return nullptr;
    }

private slots:
    void inspectAndUnload()
    {
        FakeHost host;
        const QString jid = QStringLiteral("peer@example.org");
        const QString desktop = jid + QStringLiteral("/desktop");
        const QString mobile = jid + QStringLiteral("/mobile");
        const QString occupant = QStringLiteral("room@example.org/Nick/with/slashes");
        const QString vendor = QStringLiteral("urn:vendor:unknown:<example>");
        host.caps.insert(host.key(1, desktop),
                         { QStringLiteral("urn:xmpp:receipts"), vendor,
                           QStringLiteral("urn:xmpp:avatar:metadata+notify") });
        host.caps.insert(host.key(1, mobile), {});
        host.caps.insert(host.key(2, desktop), { QStringLiteral("urn:xmpp:ping") });
        host.caps.insert(host.key(1, occupant), { QStringLiteral("urn:xmpp:omemo:2") });

        QPluginLoader loader(QString::fromLocal8Bit(qgetenv("CAPS_VIEWER_PLUGIN")));
        loader.setLoadHints(QLibrary::LoadHints());
        QObject *instance = loader.instance();
        QVERIFY2(instance, qPrintable(loader.errorString()));
        auto *plugin = qobject_cast<PsiPlugin *>(instance);
        auto *menu = qobject_cast<MenuAccessor *>(instance);
        auto *mucMenu = qobject_cast<MucOccupantMenuAccessor *>(instance);
        auto *contactAccessor = qobject_cast<ContactInfoAccessor *>(instance);
        auto *accountAccessor = qobject_cast<AccountInfoAccessor *>(instance);
        auto *capsAccessor = qobject_cast<ContactCapabilitiesAccessor *>(instance);
        QVERIFY(plugin && menu && mucMenu && contactAccessor && accountAccessor && capsAccessor);
        contactAccessor->setContactInfoAccessingHost(&host);
        accountAccessor->setAccountInfoAccessingHost(&host);

        // An older host cannot inject the new API. It must not enable the plugin.
        QVERIFY(!plugin->enable());
        QMenu parent;
        QVERIFY(!menu->getContactAction(&parent, 1, jid));

        capsAccessor->setContactCapabilitiesAccessingHost(&host);
        QVERIFY(plugin->enable());
        QPointer<QAction> action = menu->getContactAction(&parent, 1, jid);
        QVERIFY(action);
        parent.addAction(action);
        QVERIFY(host.capsCalls.isEmpty());
        action->trigger();
        QPointer<QDialog> window = dialog();
        QVERIFY(window);
        auto *resources = window->findChild<QComboBox *>(QStringLiteral("capabilitiesResources"));
        auto *status = window->findChild<QLabel *>(QStringLiteral("capabilitiesStatus"));
        auto *table = window->findChild<QTreeWidget *>(QStringLiteral("capabilitiesTable"));
        auto *search = window->findChild<QLineEdit *>(QStringLiteral("capabilitiesSearch"));
        auto *copy = window->findChild<QPushButton *>(QStringLiteral("capabilitiesCopy"));
        QVERIFY(resources && status && table && search && copy);
        QCOMPARE(resources->count(), 3);
        QCOMPARE(resources->currentText(), desktop);
        QCOMPARE(host.capsCalls, (QStringList { host.key(1, desktop), host.key(1, mobile),
                                               host.key(1, jid + QStringLiteral("/unknown")) }));
        QCOMPARE(table->topLevelItemCount(), 3);

        search->setText(QStringLiteral("XEP-0184"));
        int visible = 0;
        for (int i = 0; i < table->topLevelItemCount(); ++i) {
            auto *item = table->topLevelItem(i);
            if (!item->isHidden()) {
                ++visible;
                QCOMPARE(item->text(2), QStringLiteral("urn:xmpp:receipts"));
            }
        }
        QCOMPARE(visible, 1);
        search->setText(QStringLiteral("notifications"));
        visible = 0;
        for (int i = 0; i < table->topLevelItemCount(); ++i) {
            auto *item = table->topLevelItem(i);
            if (!item->isHidden()) {
                ++visible;
                QCOMPARE(item->text(2), QStringLiteral("urn:xmpp:avatar:metadata+notify"));
            }
        }
        QCOMPARE(visible, 1);
        search->setText(QStringLiteral("vendor:unknown"));
        for (int i = 0; i < table->topLevelItemCount(); ++i) {
            auto *item = table->topLevelItem(i);
            if (!item->isHidden()) {
                QCOMPARE(item->text(2), vendor);
                QVERIFY(item->text(1).isEmpty());
                item->setSelected(true);
            }
        }
        QVERIFY(copy->isEnabled());
        copy->click();
        QCOMPARE(QApplication::clipboard()->text(), vendor);

        search->clear();
        resources->setCurrentIndex(resources->findText(mobile));
        QCOMPARE(table->topLevelItemCount(), 0);
        QCOMPARE(status->text(), QStringLiteral("No features advertised."));
        resources->setCurrentIndex(resources->findText(jid + QStringLiteral("/unknown")));
        QCOMPARE(table->topLevelItemCount(), 0);
        QCOMPARE(status->text(), QStringLiteral("No verified capabilities available in the cache."));
        QCOMPARE(host.capsCalls.size(), 3); // Changing selection never re-queries.

        QVERIFY(plugin->disable());
        QVERIFY(window.isNull());
        QVERIFY(action.isNull());
        QVERIFY(parent.actions().isEmpty());

        QVERIFY(plugin->enable());
        host.capsCalls.clear();
        QPointer<QAction> other = menu->getContactAction(&parent, 2, jid);
        QVERIFY(other);
        other->trigger();
        window = dialog();
        QVERIFY(window);
        table = window->findChild<QTreeWidget *>(QStringLiteral("capabilitiesTable"));
        QVERIFY(table);
        QCOMPARE(host.capsCalls, (QStringList { host.key(2, desktop) }));
        QCOMPARE(table->topLevelItemCount(), 1);
        QCOMPARE(table->topLevelItem(0)->text(2), QStringLiteral("urn:xmpp:ping"));
        QVERIFY(plugin->disable());
        QVERIFY(window.isNull());

        QVERIFY(plugin->enable());
        host.resourceCalls.clear();
        host.capsCalls.clear();
        QPointer<QAction> muc = mucMenu->getMucOccupantAction(&parent, 1, occupant);
        QVERIFY(muc);
        muc->trigger();
        window = dialog();
        QVERIFY(window);
        QVERIFY(host.resourceCalls.isEmpty());
        QCOMPARE(host.capsCalls, (QStringList { host.key(1, occupant) }));
        QVERIFY(plugin->disable());
        QVERIFY(window.isNull());
        QVERIFY(muc.isNull());

        QVERIFY(plugin->enable());
        QPointer<QAction> stale = menu->getContactAction(&parent, 1, jid);
        QVERIFY(stale);
        host.ids[1] = QStringLiteral("replacement-account");
        stale->trigger();
        QVERIFY(!dialog());
        QVERIFY(plugin->disable());
        QVERIFY(stale.isNull());
        QVERIFY2(loader.unload(), qPrintable(loader.errorString()));
    }
};

QTEST_MAIN(ClientCapabilitiesTest)
#include "clientcapabilities_test.moc"
