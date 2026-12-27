// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDomDocument>

inline QDomElement versionError(const QDomElement &iq, QDomDocument &doc)
{
    const auto from = iq.attribute("from");
    const auto query = iq.firstChildElement();
    auto reply = doc.createElement("iq");
    reply.setAttribute("type", "error");
    reply.setAttribute("id", iq.attribute("id"));
    if (!from.isEmpty())
        reply.setAttribute("to", from);
    reply.appendChild(doc.importNode(query, true));
    auto error = doc.createElement("error");
    error.setAttribute("type", "cancel");
    error.appendChild(doc.createElementNS("urn:ietf:params:xml:ns:xmpp-stanzas", "feature-not-implemented"));
    reply.appendChild(error);
    return reply;
}
