// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDomDocument>
#include <QVariantMap>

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

inline QDomElement versionResult(const QDomElement &iq, QDomDocument &doc, const QVariantMap &info)
{
    auto reply = doc.createElement("iq");
    reply.setAttribute("type", "result");
    reply.setAttribute("id", iq.attribute("id"));
    if (!iq.attribute("from").isEmpty())
        reply.setAttribute("to", iq.attribute("from"));
    auto query = doc.createElementNS("jabber:iq:version", "query");
    const auto add = [&](const QString &tag, const QString &value) {
        auto el = doc.createElement(tag);
        el.appendChild(doc.createTextNode(value));
        query.appendChild(el);
    };
    add("name", info.value("client-name").toString());
    add("version", info.value("client-version").toString());
    const auto os = (info.value("os-name").toString() + ' ' + info.value("os-version").toString()).trimmed();
    if (!os.isEmpty())
        add("os", os);
    reply.appendChild(query);
    return reply;
}

// Iris keeps previously advertised caps for the lifetime of the connection.
// Never substitute a different disco result under an already published hash.
inline void protectDiscoResult(QDomElement &iq)
{
    auto query = iq.firstChildElement("query");
    if (query.namespaceURI() != "http://jabber.org/protocol/disco#info")
        return;
    const auto identity = query.firstChildElement("identity");
    if (identity.attribute("category") != "client")
        return;
    bool exposed = identity.attribute("name") != "XMPP";
    const auto fields = query.elementsByTagName("field");
    for (int i = 0; i < fields.count(); ++i) {
        const auto field = fields.at(i).toElement();
        const auto key = field.attribute("var");
        if (key == "os" || key == "os_version" || key == "software_version"
            || (key == "software" && field.firstChildElement("value").text() != "XMPP"))
            exposed = true;
    }
    if (!exposed)
        return;
    while (!query.firstChild().isNull())
        query.removeChild(query.firstChild());
    iq.setAttribute("type", "error");
    auto doc = iq.ownerDocument();
    auto error = doc.createElement("error");
    error.setAttribute("type", "cancel");
    error.appendChild(doc.createElementNS("urn:ietf:params:xml:ns:xmpp-stanzas", "item-not-found"));
    iq.appendChild(error);
}
