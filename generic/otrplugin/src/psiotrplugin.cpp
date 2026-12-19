/*
 * psiotrplugin.cpp
 *
 * Off-the-Record Messaging plugin for Psi
 * Copyright (C) 2007-2011  Timo Engel (timo-e@freenet.de)
 *                    2011  Florian Fieber
 *
 * This program was originally written as part of a diplom thesis
 * advised by Prof. Dr. Ruediger Weis (PST Labor)
 * at the Technical University of Applied Sciences Berlin.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 */

#include "psiotrplugin.h"
#include "accountinfoaccessinghost.h"
#include "applicationinfoaccessinghost.h"
#include "contactinfoaccessinghost.h"
#include "encryptionmethodaccessinghost.h"
#include "encryptionmethodprovider.h"
#include <QSet>
#include "htmlnormalizer.h"
#include "otrrtt.h"
#include "iconfactoryaccessinghost.h"
#include "psiaccountcontrollinghost.h"
#include "psiotrclosure.h"
#include "psiotrconfig.h"

#include <QDomDocument>
#include <QDomElement>
#include <QFile>
#include <QPointer>
#include <QTextDocument>
#include <QTimer>
#include <QVariant>
#include <algorithm>
#include <qca-otr/negotiation.h>

namespace psiotr {

namespace {

    bool isDirectMessage(const QDomElement &stanza)
    {
        const auto type = stanza.attribute(QStringLiteral("type"), QStringLiteral("normal"));
        return stanza.tagName() == QLatin1String("message")
            && (type == QLatin1String("chat") || type == QLatin1String("normal"));
    }

    bool isBody(const QDomElement &element)
    {
        return element.tagName() == QLatin1String("body")
            && (element.namespaceURI().isEmpty() || element.namespaceURI() == QLatin1String("jabber:client"));
    }

    QDomElement messageBody(const QDomElement &message)
    {
        for (auto child = message.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
            if (isBody(child))
                return child;
        }
        return {};
    }

    bool isEnvelopeChild(const QDomElement &child)
    {
        if (!child.firstChildElement().isNull() || !child.text().isEmpty())
            return false;
        const auto ns   = child.namespaceURI();
        const auto name = child.localName();
        return (ns == QLatin1String("urn:xmpp:sid:0")
                && (name == QLatin1String("origin-id") || name == QLatin1String("stanza-id")))
            || (ns == QLatin1String("urn:xmpp:receipts") && name == QLatin1String("request"))
            || (ns == QLatin1String("urn:xmpp:chat-markers:0") && name == QLatin1String("markable"))
            || (ns == QLatin1String("urn:xmpp:delay") && name == QLatin1String("delay"))
            || (ns == QLatin1String("urn:xmpp:hints") && name != QLatin1String("store"))
            || (ns == QLatin1String("urn:xmpp:carbons:2") && name == QLatin1String("private"))
            || (ns == QLatin1String("urn:xmpp:eme:0") && name == QLatin1String("encryption")
                && child.attribute(QStringLiteral("namespace")) == QLatin1String("urn:xmpp:otr:0"));
    }

    bool canEncryptBody(const QDomElement &message)
    {
        const auto body = messageBody(message);
        if (body.isNull() || body.text().isEmpty())
            return false;
        for (auto child = message.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
            const auto ns = child.namespaceURI();
            if (child == body || isEnvelopeChild(child) || ns == QLatin1String("http://jabber.org/protocol/xhtml-im")
                || ns == QLatin1String("http://jabber.org/protocol/chatstates") || ns == QLatin1String("jabber:x:event")
                || ns == QLatin1String("urn:xmpp:styling:0") || ns == QLatin1String("urn:xmpp:hints"))
                continue;
            return false; // OTR protects one text body. Extra application data cannot be encoded.
        }
        return true;
    }

    QDomElement standaloneRtt(const QDomElement &message)
    {
        if (message.attribute(QStringLiteral("type")) != QLatin1String("chat"))
            return {};
        QDomElement rtt;
        for (auto child = message.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
            if (OtrRtt::isRtt(child) && rtt.isNull())
                rtt = child;
            else if (!isEnvelopeChild(child))
                return {};
        }
        return rtt;
    }

    void keepEnvelope(QDomElement &message, const QDomElement &body)
    {
        for (auto child = message.firstChildElement(); !child.isNull();) {
            const auto next = child.nextSiblingElement();
            if (child != body && !isEnvelopeChild(child))
                message.removeChild(child);
            child = next;
        }
    }

    QString endpointKey(const QString &account, const QString &contact)
    {
        return account + QLatin1Char('\n') + contact;
    }

    QString unescapeLegacyEntities(const QString &escaped)
    {
        QString plain(escaped);
        plain.replace(QStringLiteral("&lt;"), QStringLiteral("<"))
            .replace(QStringLiteral("&gt;"), QStringLiteral(">"))
            .replace(QStringLiteral("&quot;"), QStringLiteral("\""))
            .replace(QStringLiteral("&#39;"), QStringLiteral("'"))
            .replace(QStringLiteral("&amp;"), QStringLiteral("&"));
        return plain;
    }

    bool hasDirectChild(const QDomElement &parent, const QString &ns, const QString &name)
    {
        for (auto child = parent.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
            if (child.namespaceURI() == ns && child.localName() == name)
                return true;
        }
        return false;
    }

    QDomElement appendChildIfMissing(QDomElement &parent, const QString &ns, const QString &name)
    {
        if (hasDirectChild(parent, ns, name))
            return {};

        auto child = parent.ownerDocument().createElementNS(ns, name);
        parent.appendChild(child);
        return child;
    }

    void addOtrProcessingHints(QDomElement &message)
    {
        appendChildIfMissing(message, QStringLiteral("urn:xmpp:hints"), QStringLiteral("no-copy"));
        appendChildIfMissing(message, QStringLiteral("urn:xmpp:hints"), QStringLiteral("no-permanent-store"));
        appendChildIfMissing(message, QStringLiteral("urn:xmpp:carbons:2"), QStringLiteral("private"));
    }

    bool hasOtrEme(const QDomElement &message)
    {
        for (auto child = message.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
            if (child.namespaceURI() == QLatin1String("urn:xmpp:eme:0")
                && child.localName() == QLatin1String("encryption")
                && child.attribute(QStringLiteral("namespace")) == QLatin1String("urn:xmpp:otr:0")) {
                return true;
            }
        }
        return false;
    }

    void addOtrEme(QDomElement &message)
    {
        if (hasOtrEme(message))
            return;

        auto eme
            = message.ownerDocument().createElementNS(QStringLiteral("urn:xmpp:eme:0"), QStringLiteral("encryption"));
        eme.setAttribute(QStringLiteral("namespace"), QStringLiteral("urn:xmpp:otr:0"));
        message.appendChild(eme);
    }

    void removeOtrEme(QDomElement &message)
    {
        for (auto child = message.firstChildElement(); !child.isNull();) {
            const auto next = child.nextSiblingElement();
            if (child.namespaceURI() == QLatin1String("urn:xmpp:eme:0")
                && child.localName() == QLatin1String("encryption")
                && child.attribute(QStringLiteral("namespace")) == QLatin1String("urn:xmpp:otr:0")) {
                message.removeChild(child);
            }
            child = next;
        }
    }

    void clearChildren(QDomElement &element)
    {
        while (!element.firstChild().isNull())
            element.removeChild(element.firstChild());
    }

    bool isEncodedOtrMessage(const QString &message)
    {
        return message.startsWith(QLatin1String("?OTR:")) || message.startsWith(QLatin1String("?OTR|"))
            || message.startsWith(QLatin1String("?OTR,"));
    }

} // namespace

class OtrEncryptionProvider final : public QObject, public EncryptionMethodProvider
#ifdef PSI_ENCRYPTION_PROVIDER_EXTENSIONS_V1
    , public EncryptionExtraActionsProvider, public EncryptionDiscoveryProvider
#endif
{
    Q_OBJECT
#ifdef PSI_ENCRYPTION_PROVIDER_EXTENSIONS_V1
    Q_INTERFACES(EncryptionExtraActionsProvider EncryptionDiscoveryProvider)
#endif
public:
    static constexpr auto OtrNamespace = "urn:xmpp:otr:0";

    class Session final : public EncryptionMethodProvider::Session {
    public:
        Session(OtrEncryptionProvider *provider, int account, const Context &context) :
            provider_(provider), account_(account),
            contact_(context.recipients.isEmpty() ? QString() : context.recipients.constFirst())
        {
            // A session can be created solely to decrypt incoming or carbon
            // traffic. Do not start an outgoing negotiation here.
        }

        void encryptStanza(const QDomElement &stanza, const Context &operation, QObject *context,
                           Completion completion) override
        {
            if (operation.recipients.size() != 1 || contact_.isEmpty()
                || operation.recipients.constFirst() != contact_) {
                completion(failed(Error::NoRecipients, tr("OTR requires the session's selected recipient")));
                return;
            }
            const auto to = stanza.attribute(QStringLiteral("to"));
            if (!isDirectMessage(stanza) || (to != contact_ && to != contact_.section(QLatin1Char('/'), 0, 0))) {
                completion(failed(Error::InvalidInput, tr("OTR requires a direct message for the selected endpoint")));
                return;
            }
            if (operation.requireFullContent) {
                if (!context || to != contact_ || !provider_->fullContentAvailable(account_, contact_)
                    || standaloneRtt(stanza).isNull()) {
                    completion(failed(Error::Unsupported, tr("OTR full-content delivery requires a compatible secure RTT peer")));
                    return;
                }
                QDomDocument document;
                auto message = document.importNode(stanza, true).toElement();
                document.appendChild(message);
                Result result;
                if (provider_->plugin_->encryptRttElement(account_, message, contact_)) {
                    result.success = true;
                    result.stanza = message;
                } else {
                    result = failed(Error::CryptoError, tr("Could not encrypt the RTT packet with OTR"));
                }
                completion(std::move(result));
                return;
            }
            // The adapter no longer performs the body fallback for providers
            // advertising FullContent. Preserve its previous behavior for OTR's
            // ordinary messages, but never discard a live RTT extension.
            if (operation.options.value(QStringLiteral("bodyOnlyFallback")).toBool()) {
                const auto body = messageBody(stanza);
                if (body.isNull() || body.text().isEmpty()
                    || !stanza.elementsByTagNameNS(QString::fromLatin1(OtrRtt::Namespace), QStringLiteral("rtt")).isEmpty()) {
                    completion(failed(Error::InvalidInput, tr("Missing encrypted body fallback")));
                    return;
                }
                QDomDocument document;
                auto message = document.importNode(stanza, false).toElement();
                document.appendChild(message);
                message.appendChild(document.importNode(body, true));
                for (auto child = stanza.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
                    if (child.namespaceURI() == QLatin1String("urn:xmpp:hints"))
                        message.appendChild(document.importNode(child, true));
                }
                provider_->encrypt(account_, contact_, message, context, std::move(completion));
                return;
            }
            if (!canEncryptBody(stanza)) {
                completion(failed(Error::InvalidInput, tr("OTR can encrypt only a single direct message text body")));
                return;
            }
            provider_->encrypt(account_, contact_, stanza, context, std::move(completion));
        }

        void decryptStanza(const QDomElement &stanza, const Context &operation, QObject *context,
                           Completion completion) override
        {
            if (!context || !provider_->plugin_->otrEnabled()) {
                completion(failed(Error::Cancelled, tr("OTR is disabled")));
                return;
            }

            const auto contact = stanza.attribute(QStringLiteral("from"));
            Result     result;
            result.metadata.sender = contact;
            // OTR is tied to one endpoint and one online session.
            if (operation.options.value(QStringLiteral("forwardedCarbon")).toBool()
                || operation.options.value(QStringLiteral("archiveReplay")).toBool()) {
                result.success = result.metadata.protocolOnly = true;
                completion(std::move(result));
                return;
            }
            if (!isDirectMessage(stanza) || contact.isEmpty() || (!contact_.isEmpty() && contact != contact_)) {
                result.error       = Error::InvalidInput;
                result.errorString = tr("The message sender does not match the OTR session");
                completion(std::move(result));
                return;
            }

            QDomDocument document;
            auto         message = document.importNode(stanza, true).toElement();
            document.appendChild(message);
            const bool decrypted = provider_->plugin_->decryptMessageElement(account_, message, contact,
                                                                              &result.metadata.fullContentAuthenticated);
            if (message.isNull()) {
                result.success = result.metadata.protocolOnly = true;
            } else if (decrypted) {
                result.success = true;
                result.stanza  = message;
            } else {
                result.error       = Error::ProtocolError;
                result.errorString = tr("The stanza was not a valid OTR message");
            }
            completion(std::move(result));
        }

    private:
        OtrEncryptionProvider *provider_ = nullptr;
        int                    account_  = -1;
        QString                contact_;
    };

    explicit OtrEncryptionProvider(PsiOtrPlugin *plugin) : QObject(plugin), plugin_(plugin) { }

    void sessionChanged(const QString &account, const QString &contact, OtrStateChange change)
    {
        const auto key = endpointKey(account, contact);
        switch (change) {
        case OTR_STATECHANGE_GONESECURE:
        case OTR_STATECHANGE_STILLSECURE:
            finishNegotiation(key);
            break;
        case OTR_STATECHANGE_GONEINSECURE:
        case OTR_STATECHANGE_CLOSE:
        case OTR_STATECHANGE_REMOTECLOSE:
            finishNegotiation(key, Error::NoSession, tr("The OTR session ended"));
            break;
        default:
            break;
        }
    }

    void cancelNegotiations(const QString &account = {}, const QString &contact = {})
    {
        const auto keys   = negotiations_.keys();
        const auto prefix = endpointKey(account, {});
        for (const auto &key : keys) {
            if (account.isEmpty() || (contact.isEmpty() ? key.startsWith(prefix) : key == prefix + contact))
                finishNegotiation(key, Error::Cancelled, tr("OTR negotiation was cancelled"));
        }
    }

    QString      id() const override { return QStringLiteral("otr"); }
    QString      name() const override { return QObject::tr("OTR"); }
    QIcon        icon() const override { return QIcon(QStringLiteral(":/otrplugin/otr_yes.png")); }
    Capabilities capabilities() const override
    {
        // XEP-0364 section 4.5 allows plaintext XEP-0184 delivery receipts;
        // OTR cannot protect standalone chat states or displayed markers.
        return XmppStanza | TextBodyOnly | PlaintextDeliveryReceipts | FullContent;
    }
    QStringList  features() const override
    {
        return plugin_->otrEnabled()
            ? QStringList { QString::fromLatin1(OtrNamespace), QString::fromLatin1(OtrRtt::Feature) } : QStringList {};
    }
    UiCapabilities uiCapabilities() const override { return Settings; }

    Q_INVOKABLE QVariantList encryptionExtraActions(int account, const QString &jid, bool selected) const
    {
        if (!plugin_->m_enabled || jid.isEmpty())
            return {};
        const auto accountId = plugin_->m_accountInfo->getId(account);
        if (accountId.isEmpty() || accountId == QLatin1String("-1"))
            return {};
        const bool secure = selected && plugin_->otrEnabled()
            && plugin_->m_otrConnection->getMessageState(accountId, jid) == OTR_MESSAGESTATE_ENCRYPTED;
        return {
            QVariantMap { { "id", "authenticate" }, { "text", tr("Authenticate contact") },
                          { "requiresSelected", true }, { "enabled", secure } },
            QVariantMap { { "id", "session-id" }, { "text", tr("Show secure session ID") },
                          { "requiresSelected", true }, { "enabled", secure } },
            QVariantMap { { "id", "fingerprint" }, { "text", tr("Show own fingerprint") } }
        };
    }

    Q_INVOKABLE void triggerEncryptionExtraAction(int account, const QString &jid, const QString &id, QObject *scope)
    {
        const auto accountId = plugin_->m_accountInfo->getId(account);
        if (!plugin_->m_enabled || accountId.isEmpty() || accountId == QLatin1String("-1") || jid.isEmpty()) {
            if (scope)
                scope->deleteLater();
            return;
        }
        auto &closure = plugin_->m_onlineUsers[accountId][jid];
        if (!closure)
            closure = new PsiOtrClosure(accountId, jid, plugin_->m_otrConnection);
        if (id == QLatin1String("fingerprint")) {
            closure->fingerprint(false);
        } else if (scope && plugin_->otrEnabled() && closure->encrypted()) {
            if (id == QLatin1String("authenticate")) {
                closure->authenticateContact(scope);
                return;
            }
            if (id == QLatin1String("session-id"))
                closure->sessionID(false);
        }
        if (scope)
            scope->deleteLater();
    }

    // Retain the old host's handshake for builds against older Psi SDKs.
    Q_INVOKABLE void setEncryptionDiscoveryManaged(bool managed) { legacyManagedDiscovery_ = managed; }
#ifdef PSI_ENCRYPTION_PROVIDER_EXTENSIONS_V1
    void setEncryptionDiscoveryManaged(int account, bool managed) override
    {
        if (managed)
            managedDiscoveryAccounts_.insert(account);
        else
            managedDiscoveryAccounts_.remove(account);
    }
#endif
    bool discoveryManaged(int account) const
    {
        return legacyManagedDiscovery_ || managedDiscoveryAccounts_.contains(account);
    }

    Q_INVOKABLE QString encryptionDiscoveryTag(int account, const QString &jid, const QString &body) const
    {
        if (!plugin_->otrEnabled() || plugin_->m_otrConnection->getPolicy() != OTR_POLICY_AUTO
            || jid.isEmpty() || body.isEmpty() || plugin_->isXep0364Peer(account, jid)
            || plugin_->m_otrDiscoveredEndpoints.contains(endpointKey(plugin_->m_accountInfo->getId(account), jid))
            || QcaOtr::Negotiation::whitespaceBestVersion(body.toUtf8()) != 0)
            return {};
        return QString::fromLatin1(QcaOtr::Negotiation::whitespaceTag());
    }

    Q_INVOKABLE void observeEncryptionDiscovery(int account, const QString &jid, const QString &body)
    {
        if (!plugin_->otrEnabled() || jid.isEmpty()
            || QcaOtr::Negotiation::whitespaceBestVersion(body.toUtf8()) == 0)
            return;
        const auto accountId = plugin_->m_accountInfo->getId(account);
        if (accountId.isEmpty() || accountId == QLatin1String("-1"))
            return;
        QString ignored;
        plugin_->m_otrConnection->decryptMessage(accountId, jid, body, ignored);
        plugin_->noteOtrEndpoint(accountId, jid);
    }

    Q_INVOKABLE void encryptionPeerUnavailable(int account, const QString &jid)
    {
        if (!plugin_->otrEnabled() || jid.isEmpty())
            return;
        const auto accountId = plugin_->m_accountInfo->getId(account);
        if (accountId.isEmpty() || accountId == QLatin1String("-1"))
            return;

        cancelNegotiations(accountId, jid);
        if (plugin_->m_optionHost->getPluginOption(OPTION_END_WHEN_OFFLINE, DEFAULT_END_WHEN_OFFLINE).toBool())
            plugin_->m_otrConnection->expireSession(accountId, jid);

        if (auto *closure = plugin_->m_onlineUsers.value(accountId).value(jid))
            closure->updateMessageState();

        const auto key = endpointKey(accountId, jid);
        plugin_->m_otrDiscoveredEndpoints.remove(key);
        plugin_->m_xep0364Endpoints.remove(key);
        if (plugin_->m_encryptionHost)
            plugin_->m_encryptionHost->encryptionMethodStateChanged(this);
    }

    bool canDecrypt(int, const QDomElement &stanza) const override
    {
        if (!isDirectMessage(stanza))
            return false;
        if (hasOtrEme(stanza))
            return true;

        const auto body = messageBody(stanza).text();
        if (isEncodedOtrMessage(body))
            return true;
        const auto transport = body.toUtf8();
        bool       query     = false;
        QcaOtr::Negotiation::queryVersions(transport, &query);
        return query || QcaOtr::Negotiation::parseErrorMessage(transport);
    }

    Availability availability(int account, const QString &endpointJid) const override
    {
        if (!plugin_->otrEnabled() || endpointJid.isEmpty()) {
            return Availability::Unavailable;
        }

        if (plugin_->isXep0364Peer(account, endpointJid))
            return Availability::Available;

        const QString accountId = plugin_->m_accountInfo->getId(account);
        if (plugin_->m_otrDiscoveredEndpoints.contains(endpointKey(accountId, endpointJid))
            || plugin_->m_otrConnection->getMessageState(accountId, endpointJid) == OTR_MESSAGESTATE_ENCRYPTED) {
            return Availability::Available;
        }

        // Older OTR endpoints can advertise only with the XEP-0364 whitespace
        // tag (or not advertise at all), so lack of XEP-0378 caps is unknown,
        // not proof that OTR is unsupported.
        return Availability::Unknown;
    }

    bool fullContentAvailable(int account, const QString &endpointJid) const override
    {
        if (!plugin_->otrEnabled() || !endpointJid.contains(QLatin1Char('/')) || !plugin_->m_contactInfo
            || !plugin_->m_accountInfo
            || !plugin_->m_contactInfo->hasCaps(account, endpointJid, { QString::fromLatin1(OtrRtt::Feature) }))
            return false;
        const auto id = plugin_->m_accountInfo->getId(account);
        return !id.isEmpty() && id != QLatin1String("-1")
            && plugin_->m_otrConnection->getMessageState(id, endpointJid) == OTR_MESSAGESTATE_ENCRYPTED;
    }

    Session *startSession(int account, const Context &sessionContext) override
    {
        const auto accountId = plugin_->m_accountInfo->getId(account);
        if (!plugin_->otrEnabled() || accountId.isEmpty() || accountId == QLatin1String("-1")
            || sessionContext.recipients.size() > 1) {
            return nullptr;
        }

        // The incoming-decryption path intentionally uses zero recipients.
        // For an outgoing session keep the exact endpoint JID supplied by Psi;
        // XMPP transports are allowed to expose online legacy contacts as bare JIDs.
        if (sessionContext.recipients.size() == 1 && sessionContext.recipients.constFirst().isEmpty())
            return nullptr;

        return new Session(this, account, sessionContext);
    }

    QWidget *createSettingsWidget(int account, QWidget *parent) override
    {
        const auto accountId = plugin_->m_accountInfo->getId(account);
        if (!plugin_->m_enabled || accountId.isEmpty() || accountId == QLatin1String("-1"))
            return nullptr;
        return new ConfigDialog(plugin_->m_otrConnection, plugin_->m_optionHost, accountId, parent);
    }

private:
    struct PendingSend {
        QPointer<QObject> context;
        QDomDocument      document;
        Completion        completion;
        int               account;
        QString           contact;
    };

    struct Negotiation {
        QTimer            *timeout = nullptr;
        QList<PendingSend> messages;
    };

    static Result failed(Error error, const QString &text)
    {
        Result result;
        result.error       = error;
        result.errorString = text;
        return result;
    }

    void sendEncrypted(PendingSend &pending)
    {
        auto   message = pending.document.documentElement();
        Result result;
        if (plugin_->otrEnabled() && plugin_->encryptMessageElement(pending.account, message, pending.contact)) {
            result.success = true;
            result.stanza  = message;
        } else {
            result = failed(Error::CryptoError, tr("Could not encrypt the message with OTR"));
        }
        pending.completion(std::move(result));
    }

    void finishNegotiation(const QString &key, Error error = Error::None, const QString &text = {})
    {
        auto negotiation = negotiations_.take(key);
        if (!negotiation.timeout)
            return;
        negotiation.timeout->stop();
        negotiation.timeout->deleteLater();
        for (auto &pending : negotiation.messages) {
            if (!pending.context)
                continue;
            if (error == Error::None)
                sendEncrypted(pending);
            else
                pending.completion(failed(error, text));
        }
    }

    void encrypt(int account, const QString &contact, const QDomElement &stanza, QObject *context,
                 Completion completion)
    {
        if (!context || !plugin_->otrEnabled()) {
            completion(failed(Error::Cancelled, tr("OTR is disabled")));
            return;
        }
        const auto accountId = plugin_->m_accountInfo->getId(account);
        if (accountId.isEmpty() || accountId == QLatin1String("-1")) {
            completion(failed(Error::Cancelled, tr("The OTR account is unavailable")));
            return;
        }

        PendingSend pending { context, {}, std::move(completion), account, contact };
        auto        message = pending.document.importNode(stanza, true).toElement();
        pending.document.appendChild(message);
        message.setAttribute(QStringLiteral("to"), contact);
        if (plugin_->m_otrConnection->getMessageState(accountId, contact) == OTR_MESSAGESTATE_ENCRYPTED) {
            sendEncrypted(pending);
            return;
        }

        const auto key         = endpointKey(accountId, contact);
        auto      &negotiation = negotiations_[key];
        negotiation.messages.append(std::move(pending));
        connect(context, &QObject::destroyed, this, [this, key] {
            auto it = negotiations_.find(key);
            if (it == negotiations_.end())
                return;
            auto &messages = it->messages;
            messages.erase(std::remove_if(messages.begin(), messages.end(),
                                          [](const PendingSend &send) { return send.context.isNull(); }),
                           messages.end());
            if (messages.isEmpty())
                finishNegotiation(key);
        });
        if (negotiation.timeout)
            return;

        constexpr int NegotiationTimeoutMs = 30000;
        negotiation.timeout                = new QTimer(this);
        negotiation.timeout->setSingleShot(true);
        connect(negotiation.timeout, &QTimer::timeout, this, [this, key] {
            finishNegotiation(key, Error::NoSession, tr("The peer did not establish an OTR session"));
        });
        negotiation.timeout->start(NegotiationTimeoutMs);
        if (!plugin_->m_otrConnection->startSession(accountId, contact))
            finishNegotiation(key, Error::NoSession, tr("Could not start the OTR session"));
    }

    PsiOtrPlugin               *plugin_;
    QHash<QString, Negotiation> negotiations_;
    bool legacyManagedDiscovery_ = false;
    QSet<int> managedDiscoveryAccounts_;
};

PsiOtrPlugin::PsiOtrPlugin() :
    m_enabled(false), m_otrConnection(nullptr), m_onlineUsers(), m_optionHost(nullptr), m_senderHost(nullptr),
    m_applicationInfo(nullptr), m_accountHost(nullptr), m_accountInfo(nullptr), m_contactInfo(nullptr),
    m_iconHost(nullptr), m_psiEvent(nullptr), m_encryptionHost(nullptr), m_encryptionProvider(nullptr),
    m_messageBoxList()
{
}

PsiOtrPlugin::~PsiOtrPlugin() { }

QString PsiOtrPlugin::name() const { return "OTR Plugin"; }

QWidget *PsiOtrPlugin::options()
{
    // OTR settings are provided by the encryption method and embedded into
    // Psi's Security page.
    return nullptr;
}

bool PsiOtrPlugin::enable()
{
    if (m_enabled)
        return true;
    if (!m_encryptionHost || !m_optionHost || !m_applicationInfo || !m_accountInfo || !m_contactInfo || !m_senderHost
        || !m_accountHost || !m_iconHost || !m_psiEvent)
        return false;

    const QVariant policyOption = m_optionHost->getPluginOption(OPTION_POLICY, DEFAULT_POLICY);
    m_otrConnection             = new OtrMessaging(this, static_cast<OtrPolicy>(policyOption.toInt()));
    m_enabled                   = true;

    QFile f(":/otrplugin/otr_yes.png");
    if (f.open(QIODevice::ReadOnly)) {
        m_iconHost->addIcon("otrplugin/otr_yes", f.readAll());
        f.close();
    } else {
        qWarning("failed to open %s", qPrintable(f.errorString()));
    }

    f.setFileName(":/otrplugin/otr_no.png");
    if (f.open(QIODevice::ReadOnly)) {
        m_iconHost->addIcon("otrplugin/otr_no", f.readAll());
        f.close();
    } else {
        qWarning("failed to open %s", qPrintable(f.errorString()));
    }

    f.setFileName(":/otrplugin/otr_unverified.png");
    if (f.open(QIODevice::ReadOnly)) {
        m_iconHost->addIcon("otrplugin/otr_unverified", f.readAll());
        f.close();
    } else {
        qWarning("failed to open %s", qPrintable(f.errorString()));
    }

    m_encryptionProvider = new OtrEncryptionProvider(this);
    if (!m_encryptionHost->registerEncryptionMethod(m_encryptionProvider)) {
        delete m_encryptionProvider;
        m_encryptionProvider = nullptr;
        delete m_otrConnection;
        m_otrConnection = nullptr;
        m_enabled       = false;
        return false;
    }

    return true;
}

bool PsiOtrPlugin::disable()
{
    if (!m_enabled)
        return true;
    m_enabled = false;
    if (m_encryptionHost && m_encryptionProvider)
        m_encryptionHost->unregisterEncryptionMethod(m_encryptionProvider);
    delete m_encryptionProvider;
    m_encryptionProvider = nullptr;

    const QStringList accounts = m_onlineUsers.keys();
    for (const QString &account : accounts) {
        const QStringList contacts = m_onlineUsers.value(account).keys();
        for (const QString &contact : contacts) {
            if (m_onlineUsers[account][contact]->encrypted())
                m_otrConnection->endSession(account, contact);
            delete m_onlineUsers[account][contact];
        }
        m_onlineUsers[account].clear();
    }
    m_onlineUsers.clear();
    m_otrDiscoveredEndpoints.clear();
    m_xep0364Endpoints.clear();

    while (!m_messageBoxList.empty()) {
        qDeleteAll(m_messageBoxList.begin(), m_messageBoxList.end());
        m_messageBoxList.clear();
    }

    delete m_otrConnection;
    m_otrConnection = nullptr;
    return true;
}

void PsiOtrPlugin::applyOptions() { }
void PsiOtrPlugin::restoreOptions() { }

QString PsiOtrPlugin::pluginInfo()
{
    QString out;
    out += tr("Off-the-Record Messaging (OTR) is a cryptographic protocol "
              "that provides encryption for instant messaging conversations. "
              "In addition to authentication and encryption, OTR provides "
              "forward secrecy and malleable encryption.")
        + "<br/>";
    out += "<br/>";
    out += tr("In comparison with OpenPGP and OMEMO, the OTR protocol does "
              "not depend on XMPP specific structures which allows one to use it "
              "for protecting conversations via XMPP transports (to Telegram, "
              "Skype, VK, QQ and other networks).")
        + "<br/>";
    out += "<br/>";
    out += tr("OTR features:") + "<br/>";
    out += tr("* Fast and easy update of encryption keys.") + "<br/>";
    out += tr("* Simple and convenient authentication of interlocutor "
              "without necessity of comparing public key fingerprints "
              "through an outside communication channel.")
        + "<br/>";
    out += "<br/>";
    out += tr("OTR limitations:") + "<br/>";
    out += tr("* No support of offline messages.") + "<br/>";
    out += tr("* No support of carbon copies to other XMPP resources.") + "<br/>";
    out += tr("* No support of multi-user chats.") + "<br/>";
    out += tr("* No support of file transfer.") + "<br/>";
    out += "<br/>";
    out += tr("OTR provides the following guarantees:");
    out += "<dl>";
    out += "<dt>" + tr("Encryption") + "</dt>";
    out += "<dd>" + tr("No one else can read your instant messages.") + "</dd>";
    out += "<dt>" + tr("Authentication") + "</dt>";
    out += "<dd>" + tr("You are assured the correspondent is who you think it is.") + "</dd>";
    out += "<dt>" + tr("Deniability") + "</dt>";
    out += "<dd>"
        + tr("The messages you send do not have digital signatures that "
             "are checkable by a third party. Anyone can forge messages "
             "after a conversation to make them look like they came from "
             "you. However, during a conversation, your correspondent is "
             "assured the messages (s)he sees are authentic and unmodified.")
        + "</dd>";
    out += "<dt>" + tr("Perfect forward secrecy") + "</dt>";
    out += "<dd>"
        + tr("If you lose control of your private keys, no previous "
             "conversation is compromised.")
        + "</dd>";
    out += "</dl>";
    out += tr("For further information, see "
              "&lt;<a href=\"https://otr.cypherpunks.ca/\">"
              "https://otr.cypherpunks.ca/</a>&gt;.");
    return out;
}

bool PsiOtrPlugin::isXep0364Peer(int accountIndex, const QString &contact)
{
    if (contact.isEmpty() || !m_accountInfo)
        return false;

    const QString account = m_accountInfo->getId(accountIndex);
    if (m_xep0364Endpoints.contains(endpointKey(account, contact)))
        return true;

    if (m_contactInfo && m_contactInfo->hasCaps(accountIndex, contact, { QStringLiteral("urn:xmpp:otr:0") })) {
        markXep0364Peer(account, contact);
        return true;
    }

    return false;
}

void PsiOtrPlugin::markXep0364Peer(const QString &account, const QString &contact)
{
    if (contact.isEmpty())
        return;

    const QString key = endpointKey(account, contact);
    m_xep0364Endpoints.insert(key);
}

void PsiOtrPlugin::noteOtrEndpoint(const QString &account, const QString &contact)
{
    const auto key = endpointKey(account, contact);
    if (contact.isEmpty() || m_otrDiscoveredEndpoints.contains(key))
        return;
    m_otrDiscoveredEndpoints.insert(key);
    if (m_encryptionProvider)
        m_encryptionHost->encryptionMethodStateChanged(m_encryptionProvider);
}

bool PsiOtrPlugin::decryptMessageElement(int accountIndex, QDomElement &messageElement, const QString &contactOverride,
                                        bool *fullContent)
{
    if (fullContent)
        *fullContent = false;
    if (!m_enabled || messageElement.isNull()
        || messageElement.attribute(QStringLiteral("type")) == QLatin1String("error")
        || messageElement.attribute(QStringLiteral("type")) == QLatin1String("groupchat")) {
        return false;
    }

    const QString contact
        = contactOverride.isEmpty() ? messageElement.attribute(QStringLiteral("from")) : contactOverride;
    if (contact.isEmpty())
        return false;

    auto plainBody = messageBody(messageElement);
    if (plainBody.isNull())
        return false;

    const QString account = m_accountInfo->getId(accountIndex);

    // EME and XEP-0378 caps are strong signals that the remote endpoint follows
    // XEP-0364 payload semantics. Once observed, keep that knowledge for the
    // lifetime of this exact endpoint; whitespace-only discovery remains legacy.
    if (hasOtrEme(messageElement))
        markXep0364Peer(account, contact);
    const bool xep0364Peer = isXep0364Peer(accountIndex, contact);

    QString decrypted;
    QByteArray rtt;
    const OtrMessageType messageType = m_otrConnection->decryptMessage(account, contact, plainBody.text(), decrypted, &rtt);

    if (messageType == OTR_MESSAGETYPE_NONE)
        return false;

    noteOtrEndpoint(account, contact);

    if (messageType == OTR_MESSAGETYPE_IGNORE) {
        messageElement = QDomElement();
        return false;
    }

    if (!rtt.isEmpty()) {
        auto document = messageElement.ownerDocument();
        const auto element = OtrRtt::decode(rtt, document);
        if (!fullContent || element.isNull() || !contact.contains(QLatin1Char('/'))
            || !messageElement.elementsByTagNameNS(QStringLiteral("urn:xmpp:delay"), QStringLiteral("delay")).isEmpty()
            || !messageElement.elementsByTagNameNS(QStringLiteral("jabber:x:delay"), QStringLiteral("x")).isEmpty()) {
            messageElement = {};
            return false;
        }
        // Only the authenticated TLV is application content. In particular,
        // never accept outer RTT or an outer plaintext body alongside it.
        clearChildren(messageElement);
        messageElement.setAttribute(QStringLiteral("type"), QStringLiteral("chat"));
        messageElement.appendChild(element);
        addOtrEme(messageElement);
        addOtrProcessingHints(messageElement);
        appendChildIfMissing(messageElement, QStringLiteral("urn:xmpp:hints"), QStringLiteral("no-store"));
        *fullContent = true;
        return true;
    }

    // OTR authenticates its text payload. Do not dispatch unrelated
    // unauthenticated content from the surrounding XMPP stanza.
    keepEnvelope(messageElement, plainBody);

    QString bodyText = decrypted;
    if (!xep0364Peer) {
        if (Qt::mightBeRichText(decrypted)) {
            QDomDocument   document = messageElement.ownerDocument();
            HtmlNormalizer normalizer(decrypted);
            QDomElement    normalizedBody = normalizer.output(document, bodyText);

            auto htmlElement = document.createElementNS(QStringLiteral("http://jabber.org/protocol/xhtml-im"),
                                                        QStringLiteral("html"));
            htmlElement.appendChild(normalizedBody);
            messageElement.appendChild(htmlElement);
        } else {
            // Legacy OTR clients commonly treat the OTR payload as HTML even
            // without an XHTML-IM wrapper, so undo the entity escaping used on
            // our legacy outbound path.
            bodyText = unescapeLegacyEntities(decrypted);
        }
    }

    // XEP-0364 §4.1 requires XML-looking OTR plaintext to remain literal text.
    // For legacy endpoints bodyText above is the safe plain-text fallback for
    // the normalized authenticated HTML payload.
    clearChildren(plainBody);
    plainBody.appendChild(messageElement.ownerDocument().createTextNode(bodyText));

    // Keep the peer's original EME, if present, as wire evidence. The native
    // EncryptionManager already carries successful OTR decryption as metadata,
    // so do not synthesize an EME marker for legacy peers after decryption.
    return true;
}

bool PsiOtrPlugin::encryptRttElement(int accountIndex, QDomElement &message, const QString &contact)
{
    if (!m_encryptionProvider || !m_encryptionProvider->fullContentAvailable(accountIndex, contact))
        return false;
    const auto payload = OtrRtt::encode(standaloneRtt(message));
    if (payload.isEmpty())
        return false;
    const auto wire = m_otrConnection->encryptRtt(m_accountInfo->getId(accountIndex), contact, payload);
    if (wire.isEmpty())
        return false;
    clearChildren(message);
    auto body = message.ownerDocument().createElementNS(QStringLiteral("jabber:client"), QStringLiteral("body"));
    body.appendChild(message.ownerDocument().createTextNode(wire));
    message.appendChild(body);
    addOtrEme(message);
    addOtrProcessingHints(message);
    appendChildIfMissing(message, QStringLiteral("urn:xmpp:hints"), QStringLiteral("no-store"));
    return true;
}

bool PsiOtrPlugin::encryptMessageElement(int accountIndex, QDomElement &message, const QString &contactOverride)
{
    if (!m_enabled || message.isNull() || message.attribute(QStringLiteral("type")) == QLatin1String("groupchat")
        || message.attribute(QStringLiteral("type")) == QLatin1String("error")) {
        return false;
    }

    const QString contact = contactOverride.isEmpty() ? message.attribute(QStringLiteral("to")) : contactOverride;
    if (contact.isEmpty())
        return false;

    auto bodyElement = messageBody(message);
    if (bodyElement.isNull())
        return false;

    const QString account     = m_accountInfo->getId(accountIndex);
    const bool    xep0364Peer = isXep0364Peer(accountIndex, contact);
    const QString plaintext   = xep0364Peer ? bodyElement.text() : bodyElement.text().toHtmlEscaped();
    const QString encrypted   = m_otrConnection->encryptMessage(account, contact, plaintext);

    // Fail closed: never let an encryption failure fall through to sending the
    // original plaintext stanza.
    if (encrypted.isEmpty()) {
        message = QDomElement();
        return false;
    }

    clearChildren(bodyElement);
    bodyElement.appendChild(message.ownerDocument().createTextNode(encrypted));

    keepEnvelope(message, bodyElement);

    // EME also declares the XEP-0364 payload semantics to the remote endpoint.
    // Do not emit it while using legacy HTML-compatible OTR plaintext encoding.
    if (xep0364Peer)
        addOtrEme(message);
    else
        removeOtrEme(message);
    addOtrProcessingHints(message);
    return true;
}

void PsiOtrPlugin::setOptionAccessingHost(OptionAccessingHost *host) { m_optionHost = host; }

bool PsiOtrPlugin::otrEnabled() const
{
    return m_enabled && m_otrConnection && m_encryptionProvider && m_otrConnection->getPolicy() != OTR_POLICY_OFF;
}

void PsiOtrPlugin::optionChanged(const QString &)
{
    if (!m_enabled)
        return;
    const auto policy = static_cast<OtrPolicy>(m_optionHost->getPluginOption(OPTION_POLICY, DEFAULT_POLICY).toInt());
    if (m_otrConnection->getPolicy() == policy)
        return;
    m_otrConnection->setPolicy(policy);
    if (policy == OTR_POLICY_OFF) {
        m_otrConnection->clearSessions();
        for (const auto &contacts : std::as_const(m_onlineUsers))
            for (auto *closure : contacts)
                closure->updateMessageState();
    }
    if (policy == OTR_POLICY_OFF && m_encryptionProvider)
        m_encryptionProvider->cancelNegotiations();
    if (m_encryptionProvider)
        m_encryptionHost->encryptionMethodStateChanged(m_encryptionProvider);
}

void PsiOtrPlugin::setStanzaSendingHost(StanzaSendingHost *host) { m_senderHost = host; }

void PsiOtrPlugin::setApplicationInfoAccessingHost(ApplicationInfoAccessingHost *host) { m_applicationInfo = host; }

void PsiOtrPlugin::setPsiAccountControllingHost(PsiAccountControllingHost *host)
{
    m_accountHost = host;
    host->subscribeLogout(this, [this](int accountIndex) {
        if (!m_enabled)
            return;

        const auto account = m_accountInfo->getId(accountIndex);
        if (account.isEmpty() || account == QLatin1String("-1"))
            return;
        if (m_encryptionProvider)
            m_encryptionProvider->cancelNegotiations(account);
        m_otrConnection->clearSessions(account);
        for (auto *closure : m_onlineUsers.value(account))
            closure->updateMessageState();

        const QString prefix            = account + QLatin1Char('\n');
        const auto    clearAccountState = [&prefix](QSet<QString> &set) {
            for (auto it = set.begin(); it != set.end();) {
                if ((*it).startsWith(prefix))
                    it = set.erase(it);
                else
                    ++it;
            }
        };
        clearAccountState(m_otrDiscoveredEndpoints);
        clearAccountState(m_xep0364Endpoints);

        if (m_encryptionHost && m_encryptionProvider)
            m_encryptionHost->encryptionMethodStateChanged(m_encryptionProvider);
    });
}

void PsiOtrPlugin::setAccountInfoAccessingHost(AccountInfoAccessingHost *host) { m_accountInfo = host; }
void PsiOtrPlugin::setContactInfoAccessingHost(ContactInfoAccessingHost *host) { m_contactInfo = host; }
void PsiOtrPlugin::setIconFactoryAccessingHost(IconFactoryAccessingHost *host) { m_iconHost = host; }
void PsiOtrPlugin::setEncryptionMethodAccessingHost(EncryptionMethodAccessingHost *host) { m_encryptionHost = host; }
void PsiOtrPlugin::setEventCreatingHost(EventCreatingHost *host) { m_psiEvent = host; }

bool PsiOtrPlugin::incomingStanza(int accountIndex, const QDomElement &xml)
{
    // Compatibility with older hosts only. The managed path uses typed
    // discovery and presence events from the encryption controller.
    if (!otrEnabled() || m_encryptionProvider->discoveryManaged(accountIndex))
        return false;

    if (isDirectMessage(xml)) {
        if (!m_encryptionProvider->canDecrypt(accountIndex, xml))
            m_encryptionProvider->observeEncryptionDiscovery(accountIndex, xml.attribute(QStringLiteral("from")),
                                                             messageBody(xml).text());
    } else if (xml.nodeName() == QLatin1String("presence")
               && xml.attribute(QStringLiteral("type")) == QLatin1String("unavailable")) {
        m_encryptionProvider->encryptionPeerUnavailable(accountIndex, xml.attribute(QStringLiteral("from")));
    }
    return false;
}

bool PsiOtrPlugin::outgoingStanza(int accountIndex, QDomElement &xml)
{
    if (!otrEnabled() || m_encryptionProvider->discoveryManaged(accountIndex)
        || !isDirectMessage(xml) || m_encryptionProvider->canDecrypt(accountIndex, xml))
        return false;

    auto body = messageBody(xml);
    if (body.isNull())
        return false;

    // Do not advertise OTR inside another encrypted method's payload/fallback.
    if (!xml.elementsByTagNameNS(QStringLiteral("urn:xmpp:eme:0"), QStringLiteral("encryption")).isEmpty())
        return false;
    for (auto child = xml.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        if (child.tagName() == QLatin1String("encrypted")
            || (child.tagName() == QLatin1String("x") && child.namespaceURI() == QLatin1String("jabber:x:encrypted"))) {
            return false;
        }
    }
    const auto tag = m_encryptionProvider->encryptionDiscoveryTag(accountIndex, xml.attribute(QStringLiteral("to")),
                                                                 body.text());
    if (!tag.isEmpty()) {
        auto textNode = body.firstChild();
        if (textNode.isText())
            textNode.setNodeValue(textNode.nodeValue() + tag);
        else
            body.appendChild(xml.ownerDocument().createTextNode(tag));
    }
    return false;
}

bool PsiOtrPlugin::appendingChatMessage(int, const QString &, QString &body, QDomElement &, bool)
{
    // Live, local history and MAM share this presentation hook. Strip only
    // the OTR protocol marker, not arbitrary whitespace or user formatting.
    // This must not feed replayed history into the live OTR state machine.
    auto text = body.toUtf8();
    if (QcaOtr::Negotiation::stripWhitespaceTag(&text))
        body = QString::fromUtf8(text);
    return false;
}

QString PsiOtrPlugin::dataDir()
{
    return m_applicationInfo->appCurrentProfileDir(ApplicationInfoAccessingHost::DataLocation);
}

void PsiOtrPlugin::sendMessage(const QString &account, const QString &contact, const QString &message)
{
    const int accountIndex = getAccountIndexById(account);
    if (accountIndex == -1 || !m_senderHost || contact.isEmpty())
        return;

    QDomDocument document;
    auto         stanza = document.createElement(QStringLiteral("message"));
    stanza.setAttribute(QStringLiteral("to"), contact);
    stanza.setAttribute(QStringLiteral("type"), QStringLiteral("chat"));

    auto body = document.createElement(QStringLiteral("body"));
    body.appendChild(document.createTextNode(message));
    stanza.appendChild(body);

    // Processing hints are useful for all OTR traffic regardless of the peer's
    // payload convention: do not archive/copy negotiation, fragments, or data.
    addOtrProcessingHints(stanza);

    // EME declares XEP-0364 semantics. Emit it only when that endpoint has
    // advertised XEP-0378 or sent us an OTR EME marker itself.
    if (isEncodedOtrMessage(message) && isXep0364Peer(accountIndex, contact))
        addOtrEme(stanza);

    document.appendChild(stanza);
    m_senderHost->sendStanza(accountIndex, stanza);
}

void PsiOtrPlugin::notifyUser(const QString &account, const QString &contact, const QString &message,
                              const OtrNotifyType &type)
{
    QMessageBox::Icon messageBoxIcon;
    if (type == OTR_NOTIFY_ERROR)
        messageBoxIcon = QMessageBox::Critical;
    else if (type == OTR_NOTIFY_WARNING)
        messageBoxIcon = QMessageBox::Warning;
    else
        messageBoxIcon = QMessageBox::Information;

    auto *messageBox = new QMessageBox(messageBoxIcon, tr("Confirm action"), message, QMessageBox::Ok, nullptr,
                                       Qt::Dialog | Qt::MSWindowsFixedSizeDialogHint);
    m_messageBoxList.enqueue(messageBox);

    m_psiEvent->createNewEvent(getAccountIndexById(account), contact, tr("OTR Plugin: event from %1").arg(contact),
                               this, SLOT(eventActivated()));
}

void PsiOtrPlugin::eventActivated()
{
    if (!m_messageBoxList.empty()) {
        QMessageBox *messageBox = m_messageBoxList.dequeue();
        if (messageBox) {
            messageBox->exec();
            delete messageBox;
        }
    }
}

bool PsiOtrPlugin::displayOtrMessage(const QString &account, const QString &contact, const QString &message)
{
    return appendSysMsg(account, contact, message);
}

void PsiOtrPlugin::stateChange(const QString &account, const QString &contact, OtrStateChange change)
{
    if (change != OTR_STATECHANGE_GOINGSECURE)
        noteOtrEndpoint(account, contact);
    if (m_encryptionProvider) {
        m_encryptionProvider->sessionChanged(account, contact, change);
        if (m_encryptionHost)
            m_encryptionHost->encryptionMethodStateChanged(m_encryptionProvider);
    }

    if (!m_onlineUsers.value(account).contains(contact))
        m_onlineUsers[account][contact] = new PsiOtrClosure(account, contact, m_otrConnection);

    m_onlineUsers[account][contact]->updateMessageState();

    const bool verified  = m_otrConnection->isVerified(account, contact);
    const bool encrypted = m_onlineUsers[account][contact]->encrypted();
    QString    msg;
    QString    icon;

    switch (change) {
    case OTR_STATECHANGE_GOINGSECURE:
        msg = encrypted ? tr("Attempting to refresh the private conversation")
                        : tr("Attempting to start a private conversation");
        break;
    case OTR_STATECHANGE_GONESECURE:
        msg  = verified ? tr("Private conversation started") : tr("Unverified conversation started");
        icon = verified ? "otrplugin/otr_yes" : "otrplugin/otr_unverified";
        break;
    case OTR_STATECHANGE_GONEINSECURE:
        msg  = tr("Private conversation lost");
        icon = "otrplugin/otr_no";
        break;
    case OTR_STATECHANGE_CLOSE:
        msg  = tr("Private conversation closed");
        icon = "otrplugin/otr_no";
        break;
    case OTR_STATECHANGE_REMOTECLOSE:
        msg = tr("%1 has ended the private conversation with you; you should do the same.")
                  .arg(humanContact(account, contact));
        icon = "otrplugin/otr_no";
        break;
    case OTR_STATECHANGE_STILLSECURE:
        msg  = verified ? tr("Private conversation refreshed") : tr("Unverified conversation refreshed");
        icon = verified ? "otrplugin/otr_yes" : "otrplugin/otr_unverified";
        break;
    case OTR_STATECHANGE_TRUST:
        msg  = verified ? tr("Contact authenticated") : tr("Contact not authenticated");
        icon = verified ? "otrplugin/otr_yes" : "otrplugin/otr_unverified";
        break;
    }

    appendSysMsg(account, contact, msg, icon);
}

void PsiOtrPlugin::receivedSMP(const QString &account, const QString &contact, const QString &question)
{
    if (m_onlineUsers.contains(account) && m_onlineUsers.value(account).contains(contact))
        m_onlineUsers[account][contact]->receivedSMP(question);
}

void PsiOtrPlugin::updateSMP(const QString &account, const QString &contact, int progress)
{
    if (m_onlineUsers.contains(account) && m_onlineUsers.value(account).contains(contact))
        m_onlineUsers[account][contact]->updateSMP(progress);
}

QString PsiOtrPlugin::humanAccount(const QString &accountId)
{
    const QString human = getAccountNameById(accountId);
    return human.isEmpty() ? accountId : human;
}

QString PsiOtrPlugin::humanAccountPublic(const QString &accountId) { return getAccountJidById(accountId); }

QString PsiOtrPlugin::humanContact(const QString &accountId, const QString &contact)
{
    return m_contactInfo->name(getAccountIndexById(accountId), contact);
}

bool PsiOtrPlugin::appendSysMsg(const QString &account, const QString &contact, const QString &message,
                                const QString &icon)
{
    QString iconTag;
    if (!icon.isEmpty())
        iconTag = QString("<icon name=\"%1\"> ").arg(icon);
    return m_accountHost->appendSysHtmlMsg(getAccountIndexById(account), contact, iconTag + message);
}

int PsiOtrPlugin::getAccountIndexById(const QString &accountId)
{
    QString id;
    int     accountIndex = 0;
    while (((id = m_accountInfo->getId(accountIndex)) != "-1") && (id != accountId))
        ++accountIndex;
    return (id == "-1") ? -1 : accountIndex;
}

QString PsiOtrPlugin::getAccountNameById(const QString &accountId)
{
    return m_accountInfo->getName(getAccountIndexById(accountId));
}

QString PsiOtrPlugin::getAccountJidById(const QString &accountId)
{
    return m_accountInfo->getJid(getAccountIndexById(accountId));
}

} // namespace psiotr

#include "psiotrplugin.moc"
