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
#include <QSet>
#include <QTimer>
#include <QTreeWidget>
#include <QtTest>

class FakeHost : public QObject, public ContactCapabilitiesAccessingHost, public ContactInfoAccessingHost,
                 public AccountInfoAccessingHost {
    Q_OBJECT

public:
    QStringList resourceCalls;
    mutable QStringList capsCalls;
    QStringList requests;
    QStringList networkRequests;
    QSet<QString> requestable;
    QSet<QString> inFlight;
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

    QMetaObject::Connection requestContactCapabilities(int account, const QString &jid, QObject *context,
                                                       Completion completion) override
    {
        const auto k = key(account, jid);
        requests.append(k);
        if (!requestable.contains(k) || caps.contains(k))
            return {};
        if (!inFlight.contains(k)) {
            inFlight.insert(k);
            networkRequests.append(k);
        }
        return connect(this, &FakeHost::resolved, context,
                       [k, completion](const QString &target, bool available, const QStringList &features) {
                           if (target == k)
                               completion(available, features);
                       });
    }

    void finish(const QString &target, bool available, const QStringList &features = {})
    {
        inFlight.remove(target);
        if (available)
            caps.insert(target, features);
        emit resolved(target, available, features);
    }

    int watchers() const { return receivers(SIGNAL(resolved(QString,bool,QStringList))); }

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

signals:
    void resolved(const QString &target, bool available, const QStringList &features);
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
        const QString unknown = jid + QStringLiteral("/unknown");
        const QString occupant = QStringLiteral("room@example.org/Nick/with/slashes");
        const QString vendor = QStringLiteral("urn:vendor:unknown:<example>");
        host.caps.insert(host.key(1, desktop),
                         { QStringLiteral("urn:xmpp:receipts"), vendor,
                           QStringLiteral("urn:xmpp:avatar:metadata+notify") });
        host.caps.insert(host.key(1, mobile), {});
        host.caps.insert(host.key(2, desktop), { QStringLiteral("urn:xmpp:ping") });
        host.requestable.insert(host.key(1, unknown));
        host.requestable.insert(host.key(1, occupant));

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
        auto *refresh = window->findChild<QPushButton *>(QStringLiteral("capabilitiesRefresh"));
        auto *timeout = window->findChild<QTimer *>(QStringLiteral("capabilitiesTimeout"));
        QVERIFY(resources && status && table && search && copy && refresh && timeout);
        QCOMPARE(resources->count(), 3);
        QCOMPARE(resources->currentText(), desktop);
        QCOMPARE(host.capsCalls, (QStringList { host.key(1, desktop) }));
        QVERIFY(host.requests.isEmpty()); // No discovery for a cache hit or unselected resources.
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
        QVERIFY(host.requests.isEmpty()); // A known empty list is also a cache hit.
        resources->setCurrentIndex(resources->findText(unknown));
        QCOMPARE(table->topLevelItemCount(), 0);
        QCOMPARE(status->text(), QStringLiteral("Requesting capabilities..."));
        QCOMPARE(host.requests, (QStringList { host.key(1, unknown) }));
        QCOMPARE(host.watchers(), 1);
        QVERIFY(!refresh->isEnabled());
        QVERIFY(timeout->isActive());

        // A response for another resource must not populate this selection.
        host.finish(host.key(2, unknown), true, { QStringLiteral("urn:xmpp:ping") });
        QCOMPARE(table->topLevelItemCount(), 0);
        QCOMPARE(status->text(), QStringLiteral("Requesting capabilities..."));

        // Switching stops the wait without cancelling a shared Iris request.
        resources->setCurrentIndex(resources->findText(mobile));
        QCOMPARE(status->text(), QStringLiteral("No features advertised."));
        QCOMPARE(host.watchers(), 0);
        QVERIFY(!timeout->isActive());
        QVERIFY(refresh->isEnabled());

        resources->setCurrentIndex(resources->findText(unknown));
        QCOMPARE(host.requests.size(), 2);
        QCOMPARE(host.networkRequests.size(), 1); // Join the same in-flight request.
        host.finish(host.key(1, unknown), true, { QStringLiteral("urn:xmpp:ping") });
        QCOMPARE(table->topLevelItemCount(), 1);
        QCOMPARE(table->topLevelItem(0)->text(2), QStringLiteral("urn:xmpp:ping"));
        QCOMPARE(host.watchers(), 0);
        QVERIFY(refresh->isEnabled());

        // Explicit Refresh reads the current cache for this resource only.
        host.caps[host.key(1, unknown)] = QStringList { QStringLiteral("urn:xmpp:receipts") };
        refresh->click();
        QCOMPARE(table->topLevelItem(0)->text(2), QStringLiteral("urn:xmpp:receipts"));
        QCOMPARE(host.requests.size(), 2);

        // Refresh on a miss requests discovery again; a changed announcement,
        // timeout, or missing advertised caps must not leave the UI waiting.
        host.caps.remove(host.key(1, unknown));
        refresh->click();
        QCOMPARE(host.networkRequests.size(), 2);
        host.finish(host.key(1, unknown), false);
        QCOMPARE(host.watchers(), 0);
        QVERIFY(refresh->isEnabled());
        QCOMPARE(status->text(), QStringLiteral("The capabilities announcement changed. Use Refresh to try again."));

        refresh->click();
        QCOMPARE(host.watchers(), 1);
        QVERIFY(QMetaObject::invokeMethod(timeout, "timeout", Qt::DirectConnection));
        QCOMPARE(host.watchers(), 0);
        QVERIFY(refresh->isEnabled());
        QCOMPARE(status->text(), QStringLiteral("No verified response yet. Use Refresh to try again."));
        host.finish(host.key(1, unknown), true, {});
        QCOMPARE(status->text(), QStringLiteral("No verified response yet. Use Refresh to try again."));
        refresh->click();
        QCOMPARE(status->text(), QStringLiteral("No features advertised."));

        host.caps.remove(host.key(1, unknown));
        host.requestable.remove(host.key(1, unknown));
        refresh->click();
        QCOMPARE(status->text(), QStringLiteral("No verified capabilities available in the cache."));
        QCOMPARE(host.watchers(), 0);
        QVERIFY(refresh->isEnabled());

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
        host.requests.clear();
        QPointer<QAction> muc = mucMenu->getMucOccupantAction(&parent, 1, occupant);
        QVERIFY(muc);
        muc->trigger();
        window = dialog();
        QVERIFY(window);
        QVERIFY(host.resourceCalls.isEmpty());
        QCOMPARE(host.capsCalls, (QStringList { host.key(1, occupant) }));
        QCOMPARE(host.requests, (QStringList { host.key(1, occupant) }));
        QCOMPARE(host.watchers(), 1); // A MUC cache miss starts automatically on opening.
        status = window->findChild<QLabel *>(QStringLiteral("capabilitiesStatus"));
        table = window->findChild<QTreeWidget *>(QStringLiteral("capabilitiesTable"));
        refresh = window->findChild<QPushButton *>(QStringLiteral("capabilitiesRefresh"));
        QVERIFY(status && table && refresh);
        QCOMPARE(status->text(), QStringLiteral("Requesting capabilities..."));
        host.finish(host.key(1, occupant), true, { QStringLiteral("urn:xmpp:omemo:2") });
        QCOMPARE(table->topLevelItemCount(), 1);
        QCOMPARE(table->topLevelItem(0)->text(2), QStringLiteral("urn:xmpp:omemo:2"));
        host.caps.remove(host.key(1, occupant));
        refresh->click();
        QCOMPARE(host.watchers(), 1);
        QVERIFY(plugin->disable());
        QVERIFY(window.isNull());
        QVERIFY(muc.isNull());
        QCOMPARE(host.watchers(), 0);
        host.finish(host.key(1, occupant), true, {});


        QVERIFY(plugin->enable());
        // Do not let an outstanding request from a deleted or replaced account
        // update the new account's window.
        host.caps.remove(host.key(1, occupant));
        QPointer<QAction> changedAccount = mucMenu->getMucOccupantAction(&parent, 1, occupant);
        QVERIFY(changedAccount);
        changedAccount->trigger();
        window = dialog();
        QVERIFY(window);
        QCOMPARE(host.watchers(), 1);
        host.ids[1] = QStringLiteral("replacement-account");
        host.finish(host.key(1, occupant), true, { QStringLiteral("urn:xmpp:ping") });
        status = window->findChild<QLabel *>(QStringLiteral("capabilitiesStatus"));
        table = window->findChild<QTreeWidget *>(QStringLiteral("capabilitiesTable"));
        QVERIFY(status && table);
        QCOMPARE(status->text(), QStringLiteral("The account is no longer available."));
        QCOMPARE(table->topLevelItemCount(), 0);
        QCOMPARE(host.watchers(), 0);
        QVERIFY(plugin->disable());
        QVERIFY(window.isNull());
        host.ids[1] = QStringLiteral("account-a");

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
