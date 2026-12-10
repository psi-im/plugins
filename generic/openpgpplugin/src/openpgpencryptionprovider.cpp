// SPDX-License-Identifier: GPL-2.0-or-later
#include "openpgpencryptionprovider.h"
#include "oxrttreplaycache.h"
#include "accountinfoaccessinghost.h"
#include "contactinfoaccessinghost.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QRandomGenerator>
#include <QXmlStreamReader>
#include "gpgprocess.h"
#include "pgputil.h"
#include "options.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <QCoreApplication>
#include <QDomDocument>
#include <QPointer>
#include <QLoggingCategory>
#include <QProcess>
#include <memory>

using OpenPgpPluginNamespace::GpgProcess;

namespace {
Q_LOGGING_CATEGORY(openPgpLog, "psi.openpgp.provider", QtWarningMsg)
using Provider = EncryptionMethodProvider;
constexpr auto EncryptedNamespace = "jabber:x:encrypted";
constexpr auto EmeNamespace = "urn:xmpp:eme:0";
constexpr auto OxNamespace = "urn:xmpp:openpgp:0";
constexpr auto OxFeature = "urn:xmpp:openpgp:im:0";

QString bare(const QString &jid) { return jid.section(QLatin1Char('/'), 0, 0); }

QString peerKey(AccountInfoAccessingHost *host, int account, const QString &jid)
{
    const auto keys = host->getKnownPgpKeys(account);
    return keys.value(jid, keys.value(bare(jid)));
}

bool directMessage(const QDomElement &message)
{
    const auto type = message.attribute(QStringLiteral("type"), QStringLiteral("normal"));
    return message.tagName() == QLatin1String("message")
        && (type == QLatin1String("chat") || type == QLatin1String("normal"));
}

QDomElement child(const QDomElement &message, const QString &ns, const QString &name)
{
    for (auto element = message.firstChildElement(); !element.isNull(); element = element.nextSiblingElement()) {
        if (element.tagName() == name && (element.namespaceURI() == ns
            || (ns == QLatin1String("jabber:client") && element.namespaceURI().isEmpty())))
            return element;
    }
    return {};
}

// XEP-0027 protects only body text. Keep only routing/transport metadata;
// never accidentally expose unencrypted application extensions.
bool envelope(const QDomElement &element)
{
    const auto ns = element.namespaceURI();
    const auto name = element.tagName();
    if (!element.firstChildElement().isNull() || !element.text().isEmpty())
        return false;
    return (ns == QLatin1String("urn:xmpp:sid:0") && (name == "origin-id" || name == "stanza-id"))
        || (ns == QLatin1String("urn:xmpp:receipts") && name == "request")
        || (ns == QLatin1String("urn:xmpp:delay") && name == "delay")
        || (ns == QLatin1String("urn:xmpp:hints") && (name == "store" || name == "no-store"
            || name == "no-permanent-store" || name == "no-copy"))
        || (ns == QLatin1String("urn:xmpp:carbons:2") && name == "private");
}

bool encryptable(const QDomElement &message, const QDomElement &body)
{
    if (body.isNull() || body.text().isEmpty() || !body.firstChildElement().isNull())
        return false;
    for (auto element = message.firstChildElement(); !element.isNull(); element = element.nextSiblingElement()) {
        const auto ns = element.namespaceURI();
        if (element == body || envelope(element) || ns == QLatin1String("http://jabber.org/protocol/xhtml-im")
            || ns == QLatin1String("http://jabber.org/protocol/chatstates")
            || ns == QLatin1String("jabber:x:event") || ns == QLatin1String("urn:xmpp:chat-markers:0")
            || ns == QLatin1String("urn:xmpp:styling:0"))
            continue;
        return false;
    }
    return true;
}


bool supportsOx(ContactInfoAccessingHost *contacts, int account, const QString &peer)
{
    return contacts && peer.contains(QLatin1Char('/'))
        && contacts->hasCaps(account, peer, { QString::fromLatin1(OxFeature) });
}

QString keySelector(const QString &key)
{
    // Never allow a short key ID or an arbitrary GnuPG search expression.
    if (key.size() != 16 && key.size() != 40 && key.size() != 64)
        return {};
    for (const auto ch : key) {
        const auto c = ch.toLatin1();
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f')))
            return {};
    }
    return QStringLiteral("0x") + key;
}

QString fingerprint(const QDomElement &stanza)
{
    const auto ox = child(stanza, QLatin1String(OxNamespace), QStringLiteral("openpgp"));
    const auto bytes = QByteArray::fromBase64(ox.text().toLatin1());
    return bytes.isEmpty() ? QString() : QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

QString verifiedSigner(const QString &status)
{
    QString signer;
    bool decrypted = false;
    for (const auto &line : status.split(QLatin1Char('\n'))) {
        if (!line.startsWith(QLatin1String("[GNUPG:] ")))
            continue;
        const auto fields = line.split(QLatin1Char(' '));
        const auto code = fields.value(1);
        if (code == QLatin1String("DECRYPTION_OKAY"))
            decrypted = true;
        else if (code == QLatin1String("BADSIG") || code == QLatin1String("ERRSIG")
                 || code == QLatin1String("EXPSIG") || code == QLatin1String("EXPKEYSIG")
                 || code == QLatin1String("REVKEYSIG") || code == QLatin1String("BADMDC"))
            return {};
        else if (code == QLatin1String("VALIDSIG")) {
            const auto primary = fields.value(11).isEmpty() ? fields.value(2) : fields.value(11);
            if (!signer.isEmpty() || (primary.size() != 40 && primary.size() != 64) || keySelector(primary).isEmpty())
                return {};
            signer = primary;
        }
    }
    return decrypted ? signer : QString();
}

// GnuPG --with-colons escapes non-printable UID characters. XMPP UID is
// required verbatim, not merely a matching email address or arbitrary substring.
QByteArray decodeColonField(const QByteArray &field)
{
    QByteArray decoded;
    decoded.reserve(field.size());
    for (int i = 0; i < field.size(); ++i) {
        if (field.at(i) != '\\') {
            decoded.append(field.at(i));
            continue;
        }
        if (i + 3 >= field.size() || field.at(i + 1) != 'x')
            return {};
        bool ok = false;
        const auto byte = field.mid(i + 2, 2).toUInt(&ok, 16);
        if (!ok)
            return {};
        decoded.append(char(byte));
        i += 3;
    }
    return decoded;
}

bool hasXmppUid(const QByteArray &listing, const QString &signer, const QString &jid)
{
    bool primary = false;
    bool matched = false;
    bool uid = false;
    int keys = 0;
    for (const auto &line : listing.split('\n')) {
        const auto fields = line.split(':');
        const auto type = fields.value(0);
        if (type == "pub") {
            if (++keys != 1)
                return false; // An ambiguous configured key ID is not a trust anchor.
            const auto validity = fields.value(1);
            if (validity == "r" || validity == "e" || validity == "d" || validity == "i")
                return false;
            primary = true;
        } else if (type == "sub") {
            primary = false;
        } else if (type == "fpr" && primary) {
            matched = QString::fromLatin1(fields.value(9)).compare(signer, Qt::CaseInsensitive) == 0;
            primary = false;
        } else if (type == "uid" && matched) {
            const auto validity = fields.value(1);
            if (validity == "r" || validity == "e" || validity == "d" || validity == "i")
                continue;
            if (decodeColonField(fields.value(9)) == (QStringLiteral("xmpp:") + jid).toUtf8())
                uid = true;
        }
    }
    return keys == 1 && matched && uid;
}

QDomDocument signcrypt(const QDomElement &stanza, const QString &recipient)
{
    QDomDocument doc;
    const auto ns = QLatin1String(OxNamespace);
    auto root = doc.createElementNS(ns, QStringLiteral("signcrypt"));
    doc.appendChild(root);
    auto to = doc.createElementNS(ns, QStringLiteral("to"));
    to.setAttribute(QStringLiteral("jid"), recipient);
    root.appendChild(to);
    auto time = doc.createElementNS(ns, QStringLiteral("time"));
    time.setAttribute(QStringLiteral("stamp"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    root.appendChild(time);
    auto padding = doc.createElementNS(ns, QStringLiteral("rpad"));
    QByteArray random(QRandomGenerator::system()->bounded(16, 65), '\0');
    for (auto &byte : random)
        byte = char(QRandomGenerator::system()->bounded(256));
    padding.appendChild(doc.createTextNode(QString::fromLatin1(random.toBase64())));
    root.appendChild(padding);
    auto payload = doc.createElementNS(ns, QStringLiteral("payload"));
    root.appendChild(payload);
    for (auto e = stanza.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        if (envelope(e))
            continue;
        auto copy = doc.importNode(e, true).toElement();
        if (copy.namespaceURI().isEmpty() && (copy.tagName() == "body" || copy.tagName() == "subject" || copy.tagName() == "thread"))
            copy.setAttribute(QStringLiteral("xmlns"), QStringLiteral("jabber:client"));
        payload.appendChild(copy);
    }
    return doc;
}

// Preserve whitespace-only RTT insertions on Qt5 too. Reject DTDs, entity
// declarations and additional roots before accepting authenticated XML.
QDomDocument parsePayload(const QByteArray &xml)
{
    QXmlStreamReader reader(xml);
    QDomDocument doc;
    QDomElement parent;
    while (!reader.atEnd()) {
        switch (reader.readNext()) {
        case QXmlStreamReader::DTD:
        case QXmlStreamReader::EntityReference:
            return {};
        case QXmlStreamReader::StartElement: {
            auto e = doc.createElementNS(reader.namespaceUri().toString(), reader.qualifiedName().toString());
            for (const auto &a : reader.attributes()) {
                if (a.namespaceUri().isEmpty())
                    e.setAttribute(a.qualifiedName().toString(), a.value().toString());
                else
                    e.setAttributeNS(a.namespaceUri().toString(), a.qualifiedName().toString(), a.value().toString());
            }
            if (parent.isNull()) {
                if (!doc.documentElement().isNull())
                    return {};
                doc.appendChild(e);
            } else {
                parent.appendChild(e);
            }
            parent = e;
            break;
        }
        case QXmlStreamReader::EndElement:
            parent = parent.parentNode().toElement();
            break;
        case QXmlStreamReader::Characters:
            if (!parent.isNull())
                parent.appendChild(doc.createTextNode(reader.text().toString()));
            break;
        default:
            break;
        }
    }
    return reader.hasError() ? QDomDocument() : doc;
}

QDomElement checkedPayload(const QDomDocument &doc, const QString &recipient)
{
    const auto root = doc.documentElement();
    const auto ns = QLatin1String(OxNamespace);
    if (root.namespaceURI() != ns || root.localName() != QLatin1String("signcrypt"))
        return {};
    QDomElement payload;
    bool addressed = false, padding = false;
    QDateTime signedTime;
    for (auto e = root.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        if (e.namespaceURI() != ns)
            return {};
        const auto name = e.localName();
        if (name == QLatin1String("to")) {
            if (e.attribute(QStringLiteral("jid")) == recipient)
                addressed = true;
        } else if (name == QLatin1String("time")) {
            if (signedTime.isValid())
                return {};
            signedTime = QDateTime::fromString(e.attribute(QStringLiteral("stamp")), Qt::ISODate);
            if (!signedTime.isValid() || signedTime.timeSpec() == Qt::LocalTime)
                return {};
        } else if (name == QLatin1String("rpad")) {
            if (padding)
                return {};
            padding = true;
        } else if (name == QLatin1String("payload")) {
            if (!payload.isNull())
                return {};
            payload = e;
        } else {
            return {};
        }
    }
    if (!addressed || !signedTime.isValid() || payload.isNull())
        return {};
    // Historic messages remain decryptable. A live draft, unlike a final
    // body, must not be restored from an arbitrarily old signed packet.
    if (!child(payload, QStringLiteral("urn:xmpp:rtt:0"), QStringLiteral("rtt")).isNull()
        && qAbs(signedTime.secsTo(QDateTime::currentDateTimeUtc())) > 120)
        return {};
    return payload;
}

Provider::Result failure(Provider::Error error, const QString &message)
{
    Provider::Result result;
    result.error = error;
    result.errorString = message;
    return result;
}

QString tr(const char *message) { return QCoreApplication::translate("OpenPgpEncryptionProvider", message); }

class OpenPgpSession final : public QObject, public Provider::Session {
public:
    OpenPgpSession(AccountInfoAccessingHost *host, ContactInfoAccessingHost *contacts, int account,
                   const Provider::Context &session, bool ox, std::shared_ptr<OxRttReplayCache> replayCache) :
        host_(host), contacts_(contacts), account_(account), recipients_(session.recipients), ox_(ox),
        replayCache_(std::move(replayCache)) {}

    ~OpenPgpSession() override
    {
        // Pending processes belong to this session. Disconnect before the
        // QObject destructor destroys (and terminates) them.
        for (auto *process : findChildren<QProcess *>(QString(), Qt::FindDirectChildrenOnly))
            process->disconnect();
    }

    void encryptStanza(const QDomElement &stanza, const Provider::Context &operation, QObject *context,
                       Provider::Completion completion) override
    {
        if (ox_) {
            encryptOx(stanza, operation, context, std::move(completion));
            return;
        }
        if (operation.requireFullContent) {
            completion(failure(Provider::Error::Unsupported, tr("Legacy OpenPGP protects only the body")));
            return;
        }
        const auto body = child(stanza, QStringLiteral("jabber:client"), QStringLiteral("body"));
        if (!context || host_->getPgpKey(account_).isEmpty() || !directMessage(stanza) || operation.recipients.size() != 1 || recipients_.size() != 1
            || bare(operation.recipients.first()) != bare(recipients_.first())
            || bare(stanza.attribute(QStringLiteral("to"))) != bare(recipients_.first())
            || !encryptable(stanza, body)) {
            completion(failure(Provider::Error::InvalidInput, tr("OpenPGP requires a single direct message body")));
            return;
        }
        const auto key = peerKey(host_, account_, recipients_.first());
        if (key.isEmpty()) {
            completion(failure(Provider::Error::UntrustedIdentity, tr("Assign an OpenPGP key to this contact first")));
            return;
        }
        QDomDocument document;
        auto message = document.importNode(stanza, true).toElement();
        document.appendChild(message);
        run({ "--no-tty", "--armor", "--always-trust", "--encrypt", "--recipient", "0x" + key },
            body.text().toUtf8(), context,
            [document, message, completion = std::move(completion)](bool success, QByteArray output, QString error) mutable {
                const auto armor = QString::fromUtf8(output);
                const auto encrypted = success && armor.startsWith(QStringLiteral("-----BEGIN PGP MESSAGE-----"))
                    && armor.contains(QStringLiteral("-----END PGP MESSAGE-----"))
                    ? PGPUtil::instance().stripHeaderFooter(armor) : QString();
                if (encrypted.isEmpty()) {
                    completion(failure(Provider::Error::CryptoError, error.isEmpty() ? tr("OpenPGP encryption failed") : error));
                    return;
                }
                for (auto element = message.firstChildElement(); !element.isNull();) {
                    const auto next = element.nextSiblingElement();
                    if (!envelope(element))
                        message.removeChild(element);
                    element = next;
                }
                auto fallback = document.createElementNS(QStringLiteral("jabber:client"), QStringLiteral("body"));
                fallback.appendChild(document.createTextNode(tr("This message is encrypted with OpenPGP.")));
                message.appendChild(fallback);
                auto cipher = document.createElementNS(QLatin1String(EncryptedNamespace), QStringLiteral("x"));
                cipher.appendChild(document.createTextNode(encrypted));
                message.appendChild(cipher);
                auto eme = document.createElementNS(QLatin1String(EmeNamespace), QStringLiteral("encryption"));
                eme.setAttribute(QStringLiteral("namespace"), QLatin1String(EncryptedNamespace));
                message.appendChild(eme);
                Provider::Result result;
                result.success = true;
                result.stanza = message;
                qCDebug(openPgpLog) << "encrypted body through provider";
                completion(std::move(result));
            });
    }

    void decryptStanza(const QDomElement &stanza, const Provider::Context &operation, QObject *context,
                       Provider::Completion completion) override
    {
        if (ox_) {
            decryptOx(stanza, operation, context, std::move(completion));
            return;
        }
        const auto encrypted = child(stanza, QLatin1String(EncryptedNamespace), QStringLiteral("x"));
        if (!context || !directMessage(stanza) || encrypted.isNull() || encrypted.text().isEmpty()) {
            completion(failure(Provider::Error::InvalidInput, tr("Invalid OpenPGP message")));
            return;
        }
        QDomDocument document;
        auto message = document.importNode(stanza, true).toElement();
        document.appendChild(message);
        run({ "--no-tty", "--status-fd=2", "--decrypt" },
            PGPUtil::instance().addHeaderFooter(encrypted.text(), 0).toUtf8(),
            context, [document, message, completion = std::move(completion)](bool success, QByteArray output, QString error) mutable {
                // gpg --decrypt can also emit text from a signed-only
                // packet. Require the actual successful decryption status.
                if (!success || !error.split(QLatin1Char('\n')).contains(QStringLiteral("[GNUPG:] DECRYPTION_OKAY"))) {
                    completion(failure(Provider::Error::CryptoError, error.isEmpty() ? tr("OpenPGP decryption failed") : error));
                    return;
                }
                for (auto element = message.firstChildElement(); !element.isNull();) {
                    const auto next = element.nextSiblingElement();
                    if (!envelope(element))
                        message.removeChild(element);
                    element = next;
                }
                auto body = document.createElementNS(QStringLiteral("jabber:client"), QStringLiteral("body"));
                body.appendChild(document.createTextNode(QString::fromUtf8(output)));
                message.appendChild(body);
                Provider::Result result;
                result.success = true;
                result.stanza = message;
                // XEP-0027 does not authenticate the sender of the ciphertext.
                // Do not manufacture a verified sender identity or key.
                result.metadata.details.insert(QStringLiteral("senderAuthenticated"), false);
                qCDebug(openPgpLog) << "decrypted body through provider";
                completion(std::move(result));
            });
    }

private:
    void encryptOx(const QDomElement &stanza, const Provider::Context &operation, QObject *context,
                   Provider::Completion completion)
    {
        const auto to = stanza.attribute(QStringLiteral("to"));
        if (!context || !directMessage(stanza) || recipients_.size() != 1 || operation.recipients.size() != 1
            || bare(to) != bare(recipients_.first()) || bare(to) != bare(operation.recipients.first())
            || (operation.requireFullContent && !supportsOx(contacts_, account_, recipients_.first()))) {
            completion(failure(Provider::Error::Unsupported, tr("The peer does not support full-content OpenPGP")));
            return;
        }
        const auto own = keySelector(host_->getPgpKey(account_));
        const auto remote = keySelector(peerKey(host_, account_, recipients_.first()));
        if (own.isEmpty() || remote.isEmpty()) {
            completion(failure(Provider::Error::UntrustedIdentity, tr("Assign OpenPGP keys before sharing encrypted content")));
            return;
        }
        QDomDocument doc;
        auto message = doc.importNode(stanza, false).toElement();
        doc.appendChild(message);
        for (auto e = stanza.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            if (envelope(e))
                message.appendChild(doc.importNode(e, true));
        }
        if (!child(stanza, QStringLiteral("jabber:client"), QStringLiteral("body")).isNull()) {
            auto fallback = doc.createElementNS(QStringLiteral("jabber:client"), QStringLiteral("body"));
            fallback.appendChild(doc.createTextNode(tr("This message is encrypted with OpenPGP.")));
            message.appendChild(fallback);
        }
        const auto plain = signcrypt(stanza, bare(to)).toByteArray(-1);
        run({ "--no-tty", "--no-armor", "--always-trust", "--local-user", own, "--sign", "--encrypt",
              "--recipient", remote, "--recipient", own }, plain, context,
            [doc, message, completion = std::move(completion)](bool ok, QByteArray bytes, QString error) mutable {
                if (!ok || bytes.isEmpty()) {
                    completion(failure(Provider::Error::CryptoError, error.isEmpty() ? tr("OpenPGP signing and encryption failed") : error));
                    return;
                }
                auto ox = doc.createElementNS(QLatin1String(OxNamespace), QStringLiteral("openpgp"));
                ox.appendChild(doc.createTextNode(QString::fromLatin1(bytes.toBase64())));
                message.appendChild(ox);
                auto eme = doc.createElementNS(QLatin1String(EmeNamespace), QStringLiteral("encryption"));
                eme.setAttribute(QStringLiteral("namespace"), QLatin1String(OxNamespace));
                message.appendChild(eme);
                Provider::Result result;
                result.success = true;
                result.stanza = message;
                result.metadata.ciphertextFingerprint = fingerprint(message);
                qCDebug(openPgpLog) << "encrypted full content through provider";
                completion(std::move(result));
            });
    }

    void decryptOx(const QDomElement &stanza, const Provider::Context &operation, QObject *context,
                   Provider::Completion completion)
    {
        const auto from = bare(stanza.attribute(QStringLiteral("from")));
        const auto to = bare(stanza.attribute(QStringLiteral("to")));
        const auto own = bare(host_->getJid(account_));
        const auto assigned = from == own ? host_->getPgpKey(account_) : peerKey(host_, account_, from);
        const auto ox = child(stanza, QLatin1String(OxNamespace), QStringLiteral("openpgp"));
        const auto bytes = QByteArray::fromBase64(ox.text().toLatin1());
        if (!context || !directMessage(stanza) || from.isEmpty() || to.isEmpty()
            || (from != own && to != own) || keySelector(assigned).isEmpty() || bytes.isEmpty()) {
            completion(failure(Provider::Error::InvalidInput, tr("Invalid signed OpenPGP message")));
            return;
        }
        QDomDocument doc;
        auto message = doc.importNode(stanza, true).toElement();
        doc.appendChild(message);
        const bool historic = operation.options.value(QStringLiteral("archiveReplay")).toBool()
            || operation.options.value(QStringLiteral("forwardedCarbon")).toBool()
            || !stanza.elementsByTagNameNS(QStringLiteral("urn:xmpp:delay"), QStringLiteral("delay")).isEmpty()
            || !stanza.elementsByTagNameNS(QStringLiteral("jabber:x:delay"), QStringLiteral("x")).isEmpty();
        run({ "--no-tty", "--status-fd=2", "--decrypt" }, bytes, context,
            [this, doc, message, from, to, own, assigned, historic,
             context = QPointer<QObject>(context), completion = std::move(completion)]
            (bool ok, QByteArray plain, QString status) mutable {
                const auto signer = ok ? verifiedSigner(status) : QString();
                if (signer.isEmpty()) {
                    completion(failure(Provider::Error::AuthenticationFailed, tr("OpenPGP signature verification failed")));
                    return;
                }
                const auto payloadDoc = parsePayload(plain);
                const auto payload = checkedPayload(payloadDoc, to);
                if (payload.isNull() || !context) {
                    completion(failure(Provider::Error::AuthenticationFailed, tr("Invalid OpenPGP signcrypt payload or recipient")));
                    return;
                }
                const auto identity = fingerprint(message);
                // Hash the authenticated cleartext, not the mutable outer stanza
                // or ciphertext, which can be rewrapped without changing the signature.
                const auto rtt = child(payload, QStringLiteral("urn:xmpp:rtt:0"), QStringLiteral("rtt"));
                QByteArray replayKey;
                if (!rtt.isNull() && !historic) {
                    QCryptographicHash hash(QCryptographicHash::Sha256);
                    hash.addData(own.toUtf8());
                    hash.addData(QByteArray(1, '\0'));
                    hash.addData(from.toUtf8());
                    hash.addData(QByteArray(1, '\0'));
                    hash.addData(signer.toLatin1());
                    hash.addData(QByteArray(1, '\0'));
                    hash.addData(plain);
                    replayKey = hash.result();
                }
                run({ "--no-tty", "--with-colons", "--list-keys", keySelector(assigned) }, {}, context,
                    [doc, message, from, signer, payload, payloadDoc, identity, historic, replayKey,
                     cache = replayCache_,
                     completion = std::move(completion)](bool ok, QByteArray keys, QString) mutable {
                        Q_UNUSED(payloadDoc);
                        if (!ok || !hasXmppUid(keys, signer, from)) {
                            completion(failure(Provider::Error::AuthenticationFailed, tr("The signing key does not match the assigned OpenPGP key and XMPP user ID")));
                            return;
                        }
                        const bool suppressRtt = historic || (!replayKey.isEmpty() && !cache->accept(replayKey));
                        bool restoredContent = false;
                        for (auto e = message.firstChildElement(); !e.isNull();) {
                            const auto next = e.nextSiblingElement();
                            if (!envelope(e))
                                message.removeChild(e);
                            e = next;
                        }
                        for (auto e = payload.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
                            if (suppressRtt && e.namespaceURI() == QLatin1String("urn:xmpp:rtt:0")
                                && e.localName() == QLatin1String("rtt")) {
                                qCDebug(openPgpLog) << "suppressed replayed or non-live OpenPGP RTT";
                                continue;
                            }
                            restoredContent = true;
                            auto restored = doc.importNode(e, true).toElement();
                            if (e.namespaceURI() == QLatin1String("jabber:server")) {
                                restored = doc.createElementNS(QStringLiteral("jabber:client"), e.localName());
                                const auto attrs = e.attributes();
                                for (int i = 0; i < attrs.size(); ++i)
                                    restored.setAttributeNodeNS(doc.importNode(attrs.item(i), true).toAttr());
                                for (auto n = e.firstChild(); !n.isNull(); n = n.nextSibling())
                                    restored.appendChild(doc.importNode(n, true));
                            }
                            message.appendChild(restored);
                        }
                        Provider::Result result;
                        result.success = true;
                        if (restoredContent || !suppressRtt)
                            result.stanza = message;
                        else
                            result.metadata.protocolOnly = true;
                        result.metadata.sender = from;
                        result.metadata.senderKey = QByteArray::fromHex(signer.toLatin1());
                        result.metadata.fullContentAuthenticated = true;
                        result.metadata.ciphertextFingerprint = identity;
                        qCDebug(openPgpLog) << "decrypted full content through provider";
                        completion(std::move(result));
                    });
            });
    }

    using Done = std::function<void(bool, QByteArray, QString)>;
    void run(const QStringList &args, const QByteArray &input, QObject *context, Done done)
    {
        auto *process = new GpgProcess(this);
        auto completed = std::make_shared<bool>(false);
        const QPointer<QObject> guard(context);
        auto finish = [process, guard, completed, done = std::move(done)](bool success) mutable {
            if (*completed)
                return;
            *completed = true;
            const auto output = process->readAllStandardOutput();
            auto error = QString::fromUtf8(process->readAllStandardError()).trimmed();
            if (!success && error.isEmpty())
                error = process->errorString();
            process->deleteLater();
            if (guard)
                done(success, output, error);
        };
        connect(context, &QObject::destroyed, process, [process, completed] {
            if (!*completed)
                process->kill();
        });
        connect(process, &QProcess::started, process, [process, input] {
            process->write(input);
            process->closeWriteChannel();
        });
        connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), process,
                [finish](int code, QProcess::ExitStatus status) mutable {
                    finish(code == 0 && status == QProcess::NormalExit);
                });
        connect(process, &QProcess::errorOccurred, process, [finish](QProcess::ProcessError error) mutable {
            if (error == QProcess::FailedToStart)
                finish(false);
        });
        process->start(args);
    }

    AccountInfoAccessingHost *host_;
    ContactInfoAccessingHost *contacts_;
    int account_;
    QStringList recipients_;
    bool ox_;
    std::shared_ptr<OxRttReplayCache> replayCache_;
};
} // namespace

OpenPgpEncryptionProvider::OpenPgpEncryptionProvider(AccountInfoAccessingHost *accountInfo, ContactInfoAccessingHost *contacts, bool ox) :
    accountInfo_(accountInfo), contacts_(contacts), ox_(ox), gpgAvailable_(PGPUtil::instance().pgpAvailable()),
    replayCache_(ox ? std::make_shared<OxRttReplayCache>() : nullptr)
{
}
void OpenPgpEncryptionProvider::setSettingsHosts(OptionAccessingHost *options, PsiAccountControllingHost *accounts)
{
    optionHost_ = options;
    accountHost_ = accounts;
}

Provider::UiCapabilities OpenPgpEncryptionProvider::uiCapabilities() const
{
    return optionHost_ && accountHost_ ? UiCapabilities(Settings) : UiCapabilities();
}

QWidget *OpenPgpEncryptionProvider::createSettingsWidget(int account, QWidget *parent)
{
    if (!optionHost_ || !accountHost_ || accountInfo_->getId(account) == QLatin1String("-1"))
        return nullptr;

    // Both wire protocols use the same keyring, account assignments and
    // configuration. Construct the expensive key manager only on demand, and
    // keep its own Apply/OK semantics (the provider API has no apply callback).
    auto *page = new QWidget(parent);
    auto *layout = new QVBoxLayout(page);
    auto *hint = new QLabel(tr("OpenPGP and OpenPGP (OX) share GnuPG keys and settings."), page);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto *button = new QPushButton(tr("Manage OpenPGP keys and settings…"), page);
    layout->addWidget(button, 0, Qt::AlignLeft);
    layout->addStretch();

    const QString accountId = accountInfo_->getId(account);
    auto *accounts = accountInfo_;
    auto *optionsHost = optionHost_;
    auto *accountHost = accountHost_;
    QObject::connect(button, &QPushButton::clicked, page, [page, accountId, accounts, optionsHost, accountHost]() {
        if (auto *existing = page->findChild<QDialog *>(QStringLiteral("openpgpSettingsDialog"))) {
            existing->raise();
            existing->activateWindow();
            return;
        }
        int selected = 0;
        while (accounts->getId(selected) != accountId && accounts->getId(selected) != QLatin1String("-1"))
            ++selected;
        if (accounts->getId(selected) == QLatin1String("-1"))
            return;
        auto *dialog = new QDialog(page);
        dialog->setObjectName(QStringLiteral("openpgpSettingsDialog"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(tr("OpenPGP settings"));
        auto *dialogLayout = new QVBoxLayout(dialog);
        auto *options = new Options(dialog);
        options->setAttribute(Qt::WA_DeleteOnClose, false);
        options->setAccountFilter(selected);
        options->setOptionAccessingHost(optionsHost);
        options->setAccountInfoAccessingHost(accounts);
        options->setPsiAccountControllingHost(accountHost);
        options->loadSettings();
        dialogLayout->addWidget(options);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply
                                             | QDialogButtonBox::Cancel, dialog);
        dialogLayout->addWidget(buttons);
        QObject::connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, options,
                         &Options::saveSettings);
        QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, [dialog, options]() {
            options->saveSettings();
            dialog->accept();
        });
        QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
        dialog->resize(680, 480);
        dialog->open();
    });
    return page;
}

QString OpenPgpEncryptionProvider::id() const { return ox_ ? QStringLiteral("openpgp-ox") : QStringLiteral("openpgp"); }
QString OpenPgpEncryptionProvider::name() const { return ox_ ? tr("OpenPGP (OX)") : tr("OpenPGP"); }
QIcon OpenPgpEncryptionProvider::icon() const { return QIcon(QStringLiteral(":/icons/openpgp.png")); }
Provider::Capabilities OpenPgpEncryptionProvider::capabilities() const { return XmppStanza | (ox_ ? FullContent : TextBodyOnly); }
QStringList OpenPgpEncryptionProvider::features() const
{
    return ox_ && gpgAvailable_ && contacts_ ? QStringList { QString::fromLatin1(OxFeature) } : QStringList {};
}
bool OpenPgpEncryptionProvider::fullContentAvailable(int account, const QString &peer) const
{
    return ox_ && availability(account, peer) == Availability::Available && supportsOx(contacts_, account, peer)
        && !keySelector(accountInfo_->getPgpKey(account)).isEmpty()
        && !keySelector(peerKey(accountInfo_, account, peer)).isEmpty();
}
QString OpenPgpEncryptionProvider::stanzaFingerprint(int, const QDomElement &stanza) const
{
    return ox_ ? fingerprint(stanza) : QString();
}
bool OpenPgpEncryptionProvider::canDecrypt(int, const QDomElement &stanza) const
{
    return ox_ ? !child(stanza, QLatin1String(OxNamespace), QStringLiteral("openpgp")).isNull()
               : !child(stanza, QLatin1String(EncryptedNamespace), QStringLiteral("x")).isNull();
}
Provider::Availability OpenPgpEncryptionProvider::availability(int account, const QString &jid) const
{
    if (accountInfo_->getPgpKey(account).isEmpty() || !gpgAvailable_)
        return Availability::Unavailable;
    return peerKey(accountInfo_, account, jid).isEmpty() ? Availability::Unknown : Availability::Available;
}
Provider::Session *OpenPgpEncryptionProvider::startSession(int account, const Context &context)
{
    if (accountInfo_->getId(account) == QLatin1String("-1"))
        return nullptr;
    return new OpenPgpSession(accountInfo_, contacts_, account, context, ox_, replayCache_);
}
