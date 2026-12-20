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
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSet>
#include <QShortcut>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

// A deliberately small descriptive catalogue, local to this plugin. Matching
// a feature is not a claim of protocol compliance. Unknowns are kept verbatim.
// See https://xmpp.org/registrar/disco-features.html and the individual XEPs.
namespace {
struct FeatureDescription {
    const char *ns;
    const char *label;
    int         xep;
};

const FeatureDescription descriptions[] = {
    { "http://jabber.org/protocol/disco#info", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Service information"), 30 },
    { "http://jabber.org/protocol/disco#items", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Service items"), 30 },
    { "http://jabber.org/protocol/chatstates", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Typing and chat states"), 85 },
    { "urn:xmpp:ping", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Ping"), 199 },
    { "http://jabber.org/protocol/muc", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Multi-user chat"), 45 },
    { "jabber:iq:version", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Software version"), 92 },
    { "http://jabber.org/protocol/caps", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Entity capabilities"), 115 },
    { "urn:xmpp:caps", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Entity capabilities 2"), 390 },
    { "urn:xmpp:receipts", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Delivery receipts"), 184 },
    { "urn:xmpp:time", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Entity time"), 202 },
    { "urn:xmpp:avatar:metadata", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Avatar metadata"), 84 },
    { "urn:xmpp:avatar:data", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Avatar data"), 84 },
    { "http://jabber.org/protocol/nick", QT_TRANSLATE_NOOP("CapabilitiesDialog", "User nickname"), 172 },
    { "urn:xmpp:jingle:1", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Jingle sessions"), 166 },
    { "urn:xmpp:jingle:transports:ibb:1", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Jingle in-band transport"), 261 },
    { "urn:xmpp:jingle:apps:file-transfer:5", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Jingle file transfer"), 234 },
    { "urn:xmpp:jingle:apps:rtp:1", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Jingle RTP media"), 167 },
    { "urn:xmpp:jingle:transports:s5b:1", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Jingle SOCKS5 transport"), 260 },
    { "urn:xmpp:jingle:apps:rtp:audio", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Jingle audio calls"), 167 },
    { "urn:xmpp:jingle:transports:ice-udp:1", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Jingle ICE-UDP transport"), 176 },
    { "urn:xmpp:jingle:apps:rtp:video", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Jingle video calls"), 167 },
    { "jabber:x:oob", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Out-of-band links"), 66 },
    { "jabber:iq:oob", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Out-of-band transfer"), 66 },
    { "urn:xmpp:jingle-message:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Jingle call setup"), 353 },
    { "urn:xmpp:jingle:apps:dtls:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Jingle DTLS security"), 320 },
    { "urn:xmpp:bookmarks:1", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Bookmarks"), 402 },
    { "urn:xmpp:mds:displayed:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Displayed-state synchronization"), 490 },
    { "urn:xmpp:chat-markers:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Displayed markers"), 333 },
    { "urn:xmpp:jingle:jet:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Encrypted Jingle transport"), 391 },
    { "urn:xmpp:jingle:jet-omemo:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "OMEMO-encrypted Jingle transport"), 396 },
    { "jabber:x:conference", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Direct room invitations"), 249 },
    { "http://jabber.org/protocol/rosterx", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Roster exchange"), 144 },
    { "urn:xmpp:message-correct:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Message corrections"), 308 },
    { "urn:xmpp:reactions:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Message reactions"), 444 },
    { "urn:xmpp:jingle:muji:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Multi-user Jingle"), 272 },
    { "urn:xmpp:styling:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Message styling"), 393 },
    { "eu.siacs.conversations.axolotl.devicelist", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Legacy OMEMO device list"), 384 },
    { "urn:xmpp:message-retract:1", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Message retraction"), 424 },
    { "urn:xmpp:message-retract:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Message retraction (earlier version)"), 424 },
    { "http://jabber.org/protocol/tune", QT_TRANSLATE_NOOP("CapabilitiesDialog", "User tune"), 118 },
    { "http://jabber.org/protocol/commands", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Ad-hoc commands"), 50 },
    { "http://jabber.org/protocol/mood", QT_TRANSLATE_NOOP("CapabilitiesDialog", "User mood"), 107 },
    { "jabber:x:data", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Data forms"), 4 },
    { "http://jabber.org/protocol/bytestreams", QT_TRANSLATE_NOOP("CapabilitiesDialog", "SOCKS5 bytestreams"), 65 },
    { "urn:xmpp:carbons:2", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Message carbons"), 280 },
    { "urn:xmpp:sims:1", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Stateless media sharing"), 385 },
    { "urn:xmpp:reply:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Message replies"), 461 },
    { "urn:xmpp:eme:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Explicit encryption indication"), 380 },
    { "urn:xmpp:hashes:2", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Cryptographic hashes"), 300 },
    { "http://jabber.org/protocol/geoloc", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Geolocation"), 80 },
    { "vcard-temp", QT_TRANSLATE_NOOP("CapabilitiesDialog", "vCard profile"), 54 },
    { "urn:ietf:params:xml:ns:vcard-4.0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "vCard 4 profile"), 292 },
    { "urn:xmpp:attention:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Attention requests"), 224 },
    { "http://jabber.org/protocol/activity", QT_TRANSLATE_NOOP("CapabilitiesDialog", "User activity"), 108 },
    { "http://jabber.org/protocol/shim", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Stanza headers"), 131 },
    { "http://jabber.org/protocol/shim#SubID", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Subscription ID header"), 131 },
    { "urn:xmpp:omemo:2:devices", QT_TRANSLATE_NOOP("CapabilitiesDialog", "OMEMO device list"), 384 },
    { "urn:xmpp:forward:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Stanza forwarding"), 297 },
    { "http://jabber.org/protocol/rsm", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Result set management"), 59 },
    { "urn:xmpp:reference:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Message references"), 372 },
    { "urn:xmpp:fallback:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Message fallback indication"), 428 },
    { "urn:xmpp:reporting:1", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Abuse reporting"), 377 },
    { "eu.siacs.conversations.axolotl", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Legacy OMEMO"), 384 },
    { "urn:xmpp:extdisco:2", QT_TRANSLATE_NOOP("CapabilitiesDialog", "External service discovery"), 215 },
    { "urn:xmpp:omemo:2", QT_TRANSLATE_NOOP("CapabilitiesDialog", "OMEMO 2"), 384 },
    { "http://jabber.org/protocol/xhtml-im", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Formatted XHTML messages"), 71 },
    { "urn:xmpp:bob", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Bits of binary"), 231 },
    { "jabber:iq:last", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Last activity"), 12 },
    { "urn:xmpp:sid:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Stable stanza IDs"), 359 },
    { "storage:bookmarks", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Legacy bookmarks"), 48 },
    { "urn:xmpp:idle:1", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Idle indication"), 319 },
    { "urn:xmpp:mam:2", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Message archive"), 313 },
    { "urn:xmpp:rtt:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Real-time text"), 301 },
    { "urn:xmpp:sfs:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Stateless file sharing"), 447 },
    { "urn:xmpp:http:upload:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "HTTP file upload"), 363 },
    { "urn:xmpp:sm:3", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Stream management"), 198 },
    { "urn:xmpp:blocking", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Contact blocking"), 191 },
    { "urn:xmpp:otr:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Off-the-record encryption"), 0 },
    { "http://jabber.org/protocol/pubsub", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Publish-subscribe"), 60 },
    { "http://jabber.org/protocol/pubsub#publish-options", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Publish options"), 60 },
    { "urn:xmpp:microblog:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Microblogging"), 277 },
    { "urn:xmpp:openpgp:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "OpenPGP for XMPP"), 373 },
    { "urn:xmpp:openpgp:im:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "OpenPGP instant messaging"), 374 },
    { "jabber:x:encrypted", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Legacy OpenPGP encryption"), 27 },
    { "urn:xmpp:delay", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Delayed delivery"), 203 },
    { "http://jabber.org/protocol/ibb", QT_TRANSLATE_NOOP("CapabilitiesDialog", "In-band bytestreams"), 47 },
    { "jabber:iq:register", QT_TRANSLATE_NOOP("CapabilitiesDialog", "In-band registration"), 77 },
    { "jabber:iq:search", QT_TRANSLATE_NOOP("CapabilitiesDialog", "User search"), 55 },
    { "urn:xmpp:sec-label:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Security labels"), 258 },
    { "urn:xmpp:pep-vcard-conversion:0", QT_TRANSLATE_NOOP("CapabilitiesDialog", "Avatar conversion"), 398 },
};

const FeatureDescription *describe(const QString &ns)
{
    for (const auto &entry : descriptions) {
        if (ns == QLatin1String(entry.ns))
            return &entry;
    }
    return nullptr;
}

} // namespace

class CapabilitiesDialog : public QDialog {
    Q_OBJECT

public:
    CapabilitiesDialog(const QStringList &endpoints, int account, AccountInfoAccessingHost *accounts,
                       ContactCapabilitiesAccessingHost *capabilities) :
        account_(account), accounts_(accounts), capabilities_(capabilities), accountId_(accounts->getId(account)),
        accountJid_(accounts->getJid(account))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setObjectName(QStringLiteral("clientCapabilitiesDialog"));
        setWindowTitle(tr("Client capabilities"));
        resize(820, 520);

        auto *layout = new QVBoxLayout(this);
        auto *accountLabel = new QLabel(this);
        accountLabel->setTextFormat(Qt::PlainText);
        const QString accountName = accounts_->getName(account_);
        const QString accountLabelText
            = accountName.isEmpty() ? accountJid_ : tr("%1 (%2)").arg(accountName, accountJid_);
        accountLabel->setText(tr("Account: %1").arg(accountLabelText));
        accountLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(accountLabel);

        resources_ = new QComboBox(this);
        resources_->setObjectName(QStringLiteral("capabilitiesResources"));
        resources_->addItems(endpoints);
        resources_->setAccessibleName(tr("Client resource"));
        layout->addWidget(resources_);

        status_ = new QLabel(this);
        status_->setObjectName(QStringLiteral("capabilitiesStatus"));
        status_->setTextFormat(Qt::PlainText);
        layout->addWidget(status_);

        search_ = new QLineEdit(this);
        search_->setObjectName(QStringLiteral("capabilitiesSearch"));
        search_->setPlaceholderText(tr("Filter by name, XEP or namespace"));
        search_->setClearButtonEnabled(true);
        layout->addWidget(search_);

        table_ = new QTreeWidget(this);
        table_->setObjectName(QStringLiteral("capabilitiesTable"));
        table_->setHeaderLabels({ tr("Feature"), tr("Specification"), tr("Namespace") });
        table_->setRootIsDecorated(false);
        table_->setUniformRowHeights(true);
        table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        table_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        table_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        table_->header()->setSectionResizeMode(2, QHeaderView::Stretch);
        layout->addWidget(table_, 1);

        auto *note = new QLabel(tr("Verified capabilities. Advertised features do not prove protocol compliance."), this);
        note->setWordWrap(true);
        layout->addWidget(note);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
        refresh_ = buttons->addButton(tr("Refresh"), QDialogButtonBox::ActionRole);
        refresh_->setObjectName(QStringLiteral("capabilitiesRefresh"));
        copy_ = buttons->addButton(tr("Copy namespaces"), QDialogButtonBox::ActionRole);
        copy_->setObjectName(QStringLiteral("capabilitiesCopy"));
        spec_ = buttons->addButton(tr("Open XEP"), QDialogButtonBox::ActionRole);
        layout->addWidget(buttons);

        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
        connect(resources_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CapabilitiesDialog::loadSelected);
        connect(refresh_, &QPushButton::clicked, this, &CapabilitiesDialog::loadSelected);
        connect(search_, &QLineEdit::textChanged, this, &CapabilitiesDialog::filter);
        connect(table_, &QTreeWidget::itemSelectionChanged, this, &CapabilitiesDialog::updateButtons);
        connect(copy_, &QPushButton::clicked, this, &CapabilitiesDialog::copyNamespaces);
        connect(spec_, &QPushButton::clicked, this, [this] {
            const auto selected = table_->selectedItems();
            if (selected.size() != 1)
                return;
            const int xep = selected.first()->data(1, Qt::UserRole).toInt();
            if (xep > 0)
                QDesktopServices::openUrl(QUrl(QStringLiteral("https://xmpp.org/extensions/xep-%1.html")
                                                  .arg(xep, 4, 10, QLatin1Char('0'))));
        });
        auto *shortcut = new QShortcut(QKeySequence::Copy, table_);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, this, &CapabilitiesDialog::copyNamespaces);
        timeout_ = new QTimer(this);
        timeout_->setObjectName(QStringLiteral("capabilitiesTimeout"));
        timeout_->setSingleShot(true);
        timeout_->setInterval(30000);
        connect(timeout_, &QTimer::timeout, this, [this] {
            stopRequest();
            if (!checkAccount())
                return;
            status_->setText(tr("No verified response yet. Use Refresh to try again."));
        });
        loadSelected();
    }

    ~CapabilitiesDialog() override { QObject::disconnect(request_); }

private:
    bool checkAccount()
    {
        if (accounts_->getId(account_) == accountId_ && accounts_->getJid(account_) == accountJid_)
            return true;
        display(false, {});
        status_->setText(tr("The account is no longer available."));
        refresh_->setEnabled(false);
        return false;
    }

    void stopRequest()
    {
        QObject::disconnect(request_);
        request_ = {};
        timeout_->stop();
        refresh_->setEnabled(true);
    }

    void loadSelected()
    {
        stopRequest();
        if (!checkAccount())
            return;

        const QString jid = resources_->currentText();
        QStringList features;
        if (capabilities_->contactCapabilities(account_, jid, features)) {
            display(true, features);
            return;
        }
        display(false, {});
        request_ = capabilities_->requestContactCapabilities(account_, jid, this,
            [this, jid](bool available, const QStringList &result) {
                if (resources_->currentText() != jid)
                    return;
                stopRequest();
                if (!checkAccount())
                    return;
                display(available, result);
                if (!available)
                    status_->setText(tr("The capabilities announcement changed. Use Refresh to try again."));
            });
        if (request_) {
            status_->setText(tr("Requesting capabilities..."));
            refresh_->setEnabled(false);
            timeout_->start();
        } else if (capabilities_->contactCapabilities(account_, jid, features)) {
            // No wait is needed if the result became available while starting
            // discovery.
            display(true, features);
        }
    }

    void display(bool available, const QStringList &features)
    {
        table_->setSortingEnabled(false);
        table_->clear();
        if (!available) {
            status_->setText(tr("No verified capabilities available in the cache."));
        } else if (features.isEmpty()) {
            status_->setText(tr("No features advertised."));
        } else {
            status_->setText(tr("%n advertised feature(s)", nullptr, features.size()));
            for (const auto &ns : features) {
                const auto *entry = describe(ns);
                bool notifications = false;
                if (!entry && ns.endsWith(QLatin1String("+notify"))) {
                    entry = describe(ns.left(ns.size() - 7));
                    notifications = entry != nullptr;
                }
                QString label = entry ? tr(entry->label) : tr("Unknown feature");
                if (notifications)
                    label = tr("%1 (notifications)").arg(label);
                const int xep = entry ? entry->xep : 0;
                const QString spec = xep > 0 ? QStringLiteral("XEP-%1").arg(xep, 4, 10, QLatin1Char('0'))
                                             : QString();
                auto *item = new QTreeWidgetItem(table_, { label, spec, ns });
                item->setData(1, Qt::UserRole, xep);
            }
        }
        table_->setSortingEnabled(true);
        table_->sortItems(0, Qt::AscendingOrder);
        filter(search_->text());
    }

    void filter(const QString &text)
    {
        for (int i = 0; i < table_->topLevelItemCount(); ++i) {
            auto *item = table_->topLevelItem(i);
            bool match = false;
            for (int column = 0; column < 3; ++column)
                match = match || item->text(column).contains(text, Qt::CaseInsensitive);
            if (!match)
                item->setSelected(false);
            item->setHidden(!match);
        }
        updateButtons();
    }

    void updateButtons()
    {
        const auto selected = table_->selectedItems();
        copy_->setEnabled(!selected.isEmpty());
        spec_->setEnabled(selected.size() == 1 && selected.first()->data(1, Qt::UserRole).toInt() > 0);
    }

    void copyNamespaces() const
    {
        QStringList namespaces;
        for (auto *item : table_->selectedItems()) {
            if (!item->isHidden())
                namespaces.append(item->text(2));
        }
        if (!namespaces.isEmpty())
            QApplication::clipboard()->setText(namespaces.join(QLatin1Char('\n')));
    }

    int                              account_;
    AccountInfoAccessingHost         *accounts_;
    ContactCapabilitiesAccessingHost *capabilities_;
    const QString                    accountId_;
    const QString                    accountJid_;
    QMetaObject::Connection          request_;
    QTimer                          *timeout_ = nullptr;
    QComboBox                       *resources_ = nullptr;
    QLineEdit                       *search_ = nullptr;
    QTreeWidget                     *table_ = nullptr;
    QLabel                          *status_ = nullptr;
    QPushButton                     *refresh_ = nullptr;
    QPushButton                     *copy_ = nullptr;
    QPushButton                     *spec_ = nullptr;
};

class ClientCapabilitiesPlugin : public QObject,
                                 public PsiPlugin,
                                 public MenuAccessor,
                                 public MucOccupantMenuAccessor,
                                 public ContactInfoAccessor,
                                 public AccountInfoAccessor,
                                 public ContactCapabilitiesAccessor {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.psi-im.ClientCapabilitiesPlugin" FILE "psiplugin.json")
    Q_INTERFACES(PsiPlugin MenuAccessor MucOccupantMenuAccessor ContactInfoAccessor AccountInfoAccessor
                     ContactCapabilitiesAccessor)

public:
    ~ClientCapabilitiesPlugin() override { disable(); }
    QString name() const override { return QStringLiteral("Client Capabilities"); }
    QWidget *options() override { return nullptr; }
    bool enable() override
    {
        enabled_ = capabilities_ && contacts_ && accounts_;
        return enabled_;
    }
    bool disable() override
    {
        enabled_ = false;
        while (!dialogs_.isEmpty())
            delete *dialogs_.begin();
        while (!actions_.isEmpty())
            delete *actions_.begin();
        return true;
    }
    void applyOptions() override { }
    void restoreOptions() override { }

    void setContactCapabilitiesAccessingHost(ContactCapabilitiesAccessingHost *host) override { capabilities_ = host; }
    void setContactInfoAccessingHost(ContactInfoAccessingHost *host) override { contacts_ = host; }
    void setAccountInfoAccessingHost(AccountInfoAccessingHost *host) override { accounts_ = host; }

    QList<QVariantHash> getAccountMenuParam() override { return {}; }
    QList<QVariantHash> getContactMenuParam() override { return {}; }
    QAction *getAccountAction(QObject *, int) override { return nullptr; }

    QAction *getContactAction(QObject *parent, int account, const QString &jid) override
    {
        return makeAction(parent, account, jid);
    }

    QAction *getMucOccupantAction(QObject *parent, int account, const QString &occupantJid) override
    {
        return makeAction(parent, account, occupantJid);
    }

private:
    QAction *makeAction(QObject *parent, int account, const QString &jid)
    {
        if (!enabled_ || jid.isEmpty())
            return nullptr;
        const QString accountId = accounts_->getId(account);
        if (accountId.isEmpty() || accountId == QLatin1String("-1"))
            return nullptr;
        auto *action = new QAction(tr("Client capabilities..."), parent);
        actions_.insert(action);
        connect(action, &QObject::destroyed, this, [this, action] { actions_.remove(action); });
        connect(action, &QAction::triggered, this, [this, account, accountId, jid] {
            // An account number may have been recycled while a menu was open.
            if (enabled_ && accounts_->getId(account) == accountId)
                showCapabilities(account, jid);
        });
        return action;
    }

    void showCapabilities(int account, const QString &jid)
    {
        QStringList endpoints;
        if (!jid.contains(QLatin1Char('/'))) {
            const auto resources = contacts_->resources(account, jid);
            for (const auto &resource : resources) {
                if (!resource.isEmpty())
                    endpoints.append(jid + QLatin1Char('/') + resource);
            }
            endpoints.removeDuplicates();
            endpoints.sort();
        }
        if (endpoints.isEmpty())
            endpoints.append(jid);

        // Only inspect the selected resource; never discover an entire roster or room.
        auto *dialog = new CapabilitiesDialog(endpoints, account, accounts_, capabilities_);
        dialogs_.insert(dialog);
        connect(dialog, &QObject::destroyed, this, [this, dialog] { dialogs_.remove(dialog); });
        dialog->show();
    }

    bool                             enabled_ = false;
    ContactCapabilitiesAccessingHost *capabilities_ = nullptr;
    ContactInfoAccessingHost         *contacts_ = nullptr;
    AccountInfoAccessingHost         *accounts_ = nullptr;
    QSet<QAction *>                   actions_;
    QSet<QDialog *>                   dialogs_;
};

#include "clientcapabilitiesplugin.moc"
