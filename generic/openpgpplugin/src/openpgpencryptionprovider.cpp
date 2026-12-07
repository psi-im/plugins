// SPDX-License-Identifier: GPL-2.0-or-later
#include "openpgpencryptionprovider.h"
#include "accountinfoaccessinghost.h"
#include "gpgprocess.h"
#include "pgputil.h"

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
    OpenPgpSession(AccountInfoAccessingHost *host, int account, const Provider::Context &session) :
        host_(host), account_(account), recipients_(session.recipients) {}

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

    void decryptStanza(const QDomElement &stanza, const Provider::Context &, QObject *context,
                       Provider::Completion completion) override
    {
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
    int account_;
    QStringList recipients_;
};
} // namespace

OpenPgpEncryptionProvider::OpenPgpEncryptionProvider(AccountInfoAccessingHost *accountInfo) :
    accountInfo_(accountInfo), gpgAvailable_(PGPUtil::instance().pgpAvailable())
{
}
QString OpenPgpEncryptionProvider::id() const { return QStringLiteral("openpgp"); }
QString OpenPgpEncryptionProvider::name() const { return tr("OpenPGP"); }
QIcon OpenPgpEncryptionProvider::icon() const { return QIcon(QStringLiteral(":/icons/openpgp.png")); }
Provider::Capabilities OpenPgpEncryptionProvider::capabilities() const { return XmppStanza | TextBodyOnly; }
// XEP-0027 has no disco feature negotiation.
QStringList OpenPgpEncryptionProvider::features() const { return {}; }
bool OpenPgpEncryptionProvider::canDecrypt(int, const QDomElement &stanza) const
{
    return !child(stanza, QLatin1String(EncryptedNamespace), QStringLiteral("x")).isNull();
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
    return new OpenPgpSession(accountInfo_, account, context);
}
