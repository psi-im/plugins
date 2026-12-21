/*
 * redirectplugin.cpp - plugin
 * Copyright (C) 2013  Sergey Ilinykh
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

#include "redirectorplugin.h"

#include "accountinfoaccessinghost.h"
#include "optionaccessinghost.h"

#include <QRegularExpression>
#include <QUuid>

namespace {
constexpr int maxRoutes = 2048;
constexpr int maxSeen = 4096;
const auto relayPrefix = QStringLiteral("[Psi redirect #");
}

bool Redirector::enable()
{
    enabled_ = optionsHost_ && accounts_ && messages_;
    if (enabled_)
        setConfiguration(optionsHost_->getPluginOption("source-account").toString(),
                         optionsHost_->getPluginOption("jid").toString());
    return enabled_;
}

bool Redirector::disable()
{
    enabled_ = false;
    clearRoutes();
    return true;
}

void Redirector::clearRoutes()
{
    routes_.clear();
    tokensById_.clear();
    routeOrder_.clear();
    seen_.clear();
    seenOrder_.clear();
}

void Redirector::setConfiguration(const QString &accountId, const QString &target)
{
    const auto normalized = messages_->normalizeDirectJid(target);
    if (accountId_ != accountId || target_ != normalized) {
        clearRoutes();
        sourceJid_.clear();
    }
    accountId_ = accountId;
    target_ = normalized;
}

QWidget *Redirector::options()
{
    if (!enabled_)
        return nullptr;
    options_ = new QWidget;
    ui_.setupUi(options_.data());
    restoreOptions();
    return options_.data();
}

void Redirector::applyOptions()
{
    if (!options_ || !enabled_)
        return;
    setConfiguration(ui_.sourceAccount->currentData().toString(), ui_.le_jid->text());
    optionsHost_->setPluginOption("source-account", accountId_);
    optionsHost_->setPluginOption("jid", target_);
    restoreOptions();
}

void Redirector::restoreOptions()
{
    if (!options_ || !enabled_)
        return;
    ui_.sourceAccount->clear();
    ui_.sourceAccount->addItem(tr("Select an account"), QString());
    for (int account = 0;; ++account) {
        const auto id = accounts_->getId(account);
        if (id == QLatin1String("-1"))
            break;
        if (!id.isEmpty())
            ui_.sourceAccount->addItem(QStringLiteral("%1 (%2)").arg(accounts_->getName(account),
                                                                    accounts_->getJid(account)), id);
    }
    ui_.sourceAccount->setCurrentIndex(qMax(0, ui_.sourceAccount->findData(accountId_)));
    ui_.le_jid->setText(target_);
}

void Redirector::remember(const QString &key)
{
    if (key.isEmpty())
        return;
    seen_.insert(key);
    seenOrder_.enqueue(key);
    if (seenOrder_.size() > maxSeen)
        seen_.remove(seenOrder_.dequeue());
}

void Redirector::incomingDirectMessage(int account, const PluginDirectMessage &message)
{
    if (!enabled_ || accountId_.isEmpty() || target_.isEmpty() || accounts_->getId(account) != accountId_)
        return;
    const QString source = bare(messages_->normalizeDirectJid(accounts_->getJid(account)));
    const QString targetBare = bare(target_);
    if (source.isEmpty() || source == targetBare)
        return;
    if (sourceJid_ != source) {
        clearRoutes();
        sourceJid_ = source;
    }
    const auto from = message.from;
    const auto fromBare = message.fromBare;
    if (fromBare.isEmpty() || fromBare == source || message.body.trimmed().isEmpty()
        || message.body.startsWith(relayPrefix))
        return;
    const auto key = message.id.isEmpty() ? QString() : fromBare + QChar(0) + message.id;
    if (!key.isEmpty() && seen_.contains(key))
        return;

    if (fromBare == targetBare) {
        // All target resources are excluded from the forward direction. Only
        // the configured JID (or any resource of a configured bare JID) can
        // issue replies.
        if (target_ != targetBare && from != target_)
            return;
        QString token;
        QString body = message.body;
        if (!message.replyId.isEmpty()) {
            if (!message.replyToBare.isEmpty() && message.replyToBare != source)
                return;
            token = tokensById_.value(message.replyId);
        } else {
            static const QRegularExpression command(QStringLiteral("^#([0-9a-fA-F]{12})[ \\t]+([\\s\\S]+)$"));
            const auto match = command.match(body);
            if (!match.hasMatch())
                return;
            token = match.captured(1).toLower();
            body = match.captured(2);
        }
        const auto it = routes_.constFind(token);
        if (it == routes_.cend() || body.trimmed().isEmpty() || (it->encrypted && !message.encrypted))
            return;
        const auto route = it.value();
        // A protected conversation must not be downgraded in either direction.
        if (!messages_->sendDirectMessage(account, route.peer, body, route.encrypted || message.encrypted).isEmpty())
            remember(key);
        return;
    }

    QString token;
    do {
        token = QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-')).left(12);
    } while (routes_.contains(token));
    const auto body = QStringLiteral("[Psi redirect #%1]\n%2\n%3").arg(token, from, message.body);
    const auto id = messages_->sendDirectMessage(account, target_, body, message.encrypted);
    if (id.isEmpty())
        return;
    routes_.insert(token, {fromBare, id, message.encrypted});
    tokensById_.insert(id, token);
    routeOrder_.enqueue(token);
    if (routeOrder_.size() > maxRoutes) {
        const auto old = routeOrder_.dequeue();
        tokensById_.remove(routes_.take(old).outgoingId);
    }
    remember(key);
}

QString Redirector::pluginInfo()
{
    return tr("Relays live direct text messages from a selected account to a trusted JID. Reply to a forwarded "
              "message or send #token followed by your reply. Original messages remain in Psi. "
              "Reply routes are lost on restart or configuration changes.");
}
