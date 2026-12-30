// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "historyaccessor.h"
#include <QDomElement>

namespace StopSpamHistory {
inline bool record(HistoryAccessingHost *host, int account, const QDomElement &stanza, const QString &text)
{
    if (!host || text.isEmpty())
        return false;
    const auto bare = stanza.attribute(QStringLiteral("from")).section('/', 0, 0);
    if (bare.isEmpty())
        return false;
    for (auto child = stanza.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        const auto ns = child.namespaceURI().isEmpty() ? child.attribute(QStringLiteral("xmlns")) : child.namespaceURI();
        const auto name = child.localName().isEmpty() ? child.tagName() : child.localName();
        if (ns == QLatin1String("urn:xmpp:hints")
            && (name == QLatin1String("no-store") || name == QLatin1String("no-permanent-store")))
            return false;
    }
    return host->appendTemporaryNote(account, bare, text, 7 * 86400);
}
}
