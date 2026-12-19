/*
 * Copyright (C) 2020  Boris Pek <tehnick-8@yandex.ru>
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

#include <QDebug>

#include "accountinfoaccessinghost.h"
#include "gpgprocess.h"
#include "gpgtransaction.h"
#include "openpgpmessaging.h"
#include "optionaccessinghost.h"
#include "pgputil.h"
#include "psiaccountcontrollinghost.h"
#include "stanzasendinghost.h"
#include <QDomDocument>
#include <QDomElement>

using OpenPgpPluginNamespace::GpgProcess;
using OpenPgpPluginNamespace::GpgTransaction;

void OpenPgpMessaging::setStanzaSendingHost(StanzaSendingHost *host) { m_stanzaSending = host; }

void OpenPgpMessaging::setOptionAccessingHost(OptionAccessingHost *host) { m_optionHost = host; }

void OpenPgpMessaging::setAccountInfoAccessingHost(AccountInfoAccessingHost *host) { m_accountInfo = host; }

void OpenPgpMessaging::setPsiAccountControllingHost(PsiAccountControllingHost *host) { m_accountHost = host; }

bool OpenPgpMessaging::incomingStanza(int account, const QDomElement &stanza)
{
    const auto type = stanza.attribute(QStringLiteral("type"), QStringLiteral("normal"));
    if (stanza.tagName() != "message" || (type != "chat" && type != "normal"))
        return false;
    QDomElement body;
    bool keyOnly = true;
    for (auto element = stanza.firstChildElement(); !element.isNull(); element = element.nextSiblingElement()) {
        const auto ns = element.namespaceURI().isEmpty() ? element.attribute(QStringLiteral("xmlns"))
                                                         : element.namespaceURI();
        if (ns == QLatin1String("urn:xmpp:delay") || ns == QLatin1String("jabber:x:delay")
            || ns == QLatin1String("urn:xmpp:forward:0") || ns == QLatin1String("urn:xmpp:carbons:2")
            || ns.startsWith(QLatin1String("urn:xmpp:mam:")) || ns == QLatin1String("urn:xmpp:message-correct:0")
            || ns == QLatin1String("http://jabber.org/protocol/muc#user") || ns == QLatin1String("jabber:x:encrypted")
            || ns == QLatin1String("urn:xmpp:eme:0") || ns == QLatin1String("urn:xmpp:openpgp:0")
            || element.tagName() == QLatin1String("encrypted"))
            return false;
        if (element.tagName() == QLatin1String("body")
            && (ns.isEmpty() || ns == QLatin1String("jabber:client")) && body.isNull()) {
            if (!element.firstChildElement().isNull())
                return false;
            body = element;
        } else if (ns != QLatin1String("urn:xmpp:sid:0") && ns != QLatin1String("urn:xmpp:hints")) {
            // Stanza identifiers and processing hints are envelope metadata,
            // not user content. Preserve all other payloads, including receipt
            // requests, subjects, file shares and extra language-specific bodies.
            keyOnly = false;
        }
    }
    return !body.isNull() && importPublicKeyMessage(account, stanza.attribute(QStringLiteral("from")),
                                                     body.text(), keyOnly);
}

bool OpenPgpMessaging::importPublicKeyMessage(int account, const QString &from, const QString &body, bool keyOnly)
{
    if (from.isEmpty() || !m_optionHost->getPluginOption("auto-import", true).toBool())
        return false;

    int start = body.indexOf("-----BEGIN PGP PUBLIC KEY BLOCK-----");
    if (start == -1) {
        return false;
    }

    int end = body.indexOf("-----END PGP PUBLIC KEY BLOCK-----", start);
    if (end == -1) {
        return false;
    }

    const auto block = body.mid(start, end - start + QStringLiteral("-----END PGP PUBLIC KEY BLOCK-----").size());
    const QString key = block + QLatin1Char('\n');
    keyOnly = keyOnly && body.trimmed() == block;

    GpgProcess        gpg;
    const QStringList arguments { "--batch", "--import" };
    gpg.start(arguments);
    bool finished = false;
    if (gpg.waitForStarted()) {
        gpg.write(key.toUtf8());
        gpg.closeWriteChannel();
        finished = gpg.waitForFinished();
    }
    if (!finished && gpg.state() != QProcess::NotRunning) {
        gpg.kill();
        gpg.waitForFinished();
    }

    // Cut trash from gpg command output
    QString res = QString::fromUtf8(gpg.readAllStandardError());
    res         = m_stanzaSending->escape(res.mid(0, res.indexOf('\n')));
    res.replace("&quot;", "\"");
    res.replace("&lt;", "<");
    res.replace("&gt;", ">");
    m_accountHost->appendSysMsg(account, from, res);

    // A failed start, crash, timeout or import error must not hide the message.
    const bool imported = finished && gpg.exitStatus() == QProcess::NormalExit && gpg.exitCode() == 0;
    const bool consumed = keyOnly && imported && m_optionHost->getPluginOption("hide-key-message", true).toBool();
    if (imported)
        qDebug().noquote() << (consumed ? "OpenPGP key-only message consumed" : "OpenPGP key message preserved");
    return consumed;
}

bool OpenPgpMessaging::outgoingStanza(int account, QDomElement &stanza)
{
    if (stanza.tagName() != "presence")
        return false;
    const auto type = stanza.attribute(QStringLiteral("type"), QStringLiteral("available"));
    if (type != QLatin1String("available") && type != QLatin1String("unavailable"))
        return false;
    QString status;
    for (auto element = stanza.firstChildElement(); !element.isNull(); element = element.nextSiblingElement()) {
        const auto ns = element.namespaceURI().isEmpty() ? element.attribute(QStringLiteral("xmlns"))
                                                         : element.namespaceURI();
        // Do not sign a MUC join before the room appears in the contact list.
        if (ns == QLatin1String("http://jabber.org/protocol/muc") || ns == QLatin1String("jabber:x:signed"))
            return false;
        if (element.tagName() == QLatin1String("status")
            && (ns.isEmpty() || ns == QLatin1String("jabber:client")) && status.isNull())
            status = element.text();
    }
    const auto signature = presenceSignature(account, status);
    if (signature.isNull())
        return false;
    stanza.appendChild(stanza.ownerDocument().importNode(signature, true));
    return true;
}

void OpenPgpMessaging::sendPublicKey(int account, const QString &toJid, const QString &keyId, const QString &userId)
{
    const QStringList arguments { "--armor", "--export", "0x" + keyId };

    GpgProcess gpg;
    gpg.start(arguments);
    gpg.waitForFinished();

    if (!gpg.success())
        return;

    const QString &&key = QString::fromUtf8(gpg.readAllStandardOutput());

    m_stanzaSending->sendMessage(account, toJid, key, "", "chat");

    QString res = tr("Public key \"%1\" sent").arg(userId);
    res         = m_stanzaSending->escape(res);
    res.replace("&quot;", "\"");
    res.replace("&lt;", "<");
    res.replace("&gt;", ">");
    m_accountHost->appendSysMsg(account, toJid, res);
}

QDomElement OpenPgpMessaging::presenceSignature(int account, const QString &status)
{
    const QString keyId = m_accountInfo->getPgpKey(account);
    if (keyId.isEmpty() || !m_optionHost->getPluginOption("sign-presence", true).toBool())
        return {};

    GpgTransaction transaction(GpgTransaction::Type::Sign, keyId);
    transaction.setStdInString(status);

    if (transaction.executeNow()) {
        const QString &&signedStatus = PGPUtil::instance().stripHeaderFooter(transaction.stdOutString());
        if (signedStatus.isEmpty())
            return {};

        QDomDocument doc;
        QDomElement signature = doc.createElementNS(QStringLiteral("jabber:x:signed"), QStringLiteral("x"));
        signature.appendChild(doc.createTextNode(signedStatus));
        doc.appendChild(signature);
        return signature;
    } else {
        PGPUtil::showDiagnosticText(
            tr("There was an error trying to sign your status.\nReason: %1.").arg(transaction.stdErrString()),
            transaction.errorString());
        return {};
    }
}
