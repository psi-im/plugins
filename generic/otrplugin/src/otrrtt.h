// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QDomDocument>
#include <QXmlStreamReader>
#include <qca-otr/tlv.h>

namespace psiotr::OtrRtt {
// Private, versioned extension; not an assigned OTR TLV number.
// A versioned payload discriminator prevents interpreting unrelated private TLVs.
constexpr quint16 TlvType = 0x5053;
constexpr auto Feature = "https://psi-im.org/protocol/otr-rtt/0";
constexpr auto Namespace = "urn:xmpp:rtt:0";

inline const QByteArray &prefix()
{
    static const QByteArray value = QByteArray(Feature) + '\0';
    return value;
}

// Extract only an unambiguous, standalone application TLV from authenticated
// OTR data. Padding is allowed; other control/application TLVs are not.
inline QByteArray payload(const QByteArray &plaintext, const QVector<QcaOtr::Tlv> &tlvs)
{
    if (!plaintext.isEmpty())
        return {};
    QByteArray result;
    for (const auto &tlv : tlvs) {
        if (tlv.type == static_cast<quint16>(QcaOtr::TlvType::Padding))
            continue;
        if (tlv.type != TlvType || !result.isEmpty() || !tlv.value.startsWith(prefix())
            || tlv.value.size() <= prefix().size() || tlv.value.size() > 65535)
            return {};
        result = tlv.value;
    }
    return result;
}

inline bool isRtt(const QDomElement &element)
{
    return element.namespaceURI() == QLatin1String(Namespace) && element.localName() == QLatin1String("rtt");
}

inline QByteArray encode(const QDomElement &element)
{
    if (!isRtt(element))
        return {};
    QDomDocument document;
    document.appendChild(document.importNode(element, true));
    auto bytes = prefix() + document.toByteArray(-1);
    return bytes.size() <= 65535 ? bytes : QByteArray();
}

// Only RTT and its direct actions are restored, never an arbitrary XML stanza.
// Stream parsing preserves whitespace-only insertions on Qt5 as well as Qt6.
inline QDomElement decode(const QByteArray &bytes, QDomDocument &document)
{
    if (bytes.size() > 65535 || !bytes.startsWith(prefix()))
        return {};
    QXmlStreamReader reader(bytes.mid(prefix().size()));
    QDomElement root, action;
    int depth = 0;
    while (!reader.atEnd()) {
        switch (reader.readNext()) {
        case QXmlStreamReader::DTD:
        case QXmlStreamReader::EntityReference:
            return {};
        case QXmlStreamReader::StartElement: {
            const auto name = reader.name().toString();
            if (reader.namespaceUri().toString() != QLatin1String(Namespace)
                || depth > 1 || (depth == 0 && (!root.isNull() || name != QLatin1String("rtt")))
                || (depth == 1 && name != QLatin1String("t") && name != QLatin1String("e") && name != QLatin1String("w")))
                return {};
            auto element = document.createElementNS(QString::fromLatin1(Namespace), name);
            for (const auto &attr : reader.attributes()) {
                if (!attr.namespaceUri().isEmpty())
                    return {};
                element.setAttribute(attr.name().toString(), attr.value().toString());
            }
            if (depth++ == 0)
                root = element;
            else {
                action = element;
                root.appendChild(action);
            }
            break;
        }
        case QXmlStreamReader::EndElement:
            --depth;
            if (depth == 1)
                action = {};
            break;
        case QXmlStreamReader::Characters:
            if (depth == 2 && action.localName() == QLatin1String("t"))
                action.appendChild(document.createTextNode(reader.text().toString()));
            else if (!reader.isWhitespace())
                return {};
            break;
        default:
            break;
        }
    }
    return reader.hasError() || depth != 0 ? QDomElement() : root;
}
} // namespace psiotr::OtrRtt
