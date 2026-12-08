/*
 * SPDX-FileCopyrightText: 2026 Sergei Ilinykh
 * SPDX-License-Identifier: MIT
 */

#include "htmlnormalizer.h"
#include "otrmessaging.h"
#include "otrrtt.h"

#include <QByteArray>
#include <QDomDocument>

int main()
{
    const QByteArray          value = QByteArray::fromHex("00112233445566778899aabbccddeeff00112233");
    const psiotr::Fingerprint fingerprint(value, QStringLiteral("account"), QStringLiteral("peer"), { });
    if (!fingerprint.isValid() || fingerprint.value != value || fingerprint.fingerprintHuman.isEmpty())
        return 1;

    const psiotr::Fingerprint copy = fingerprint;
    if (!copy.isValid() || copy.value != value)
        return 2;

    HtmlNormalizer normalizer(QStringLiteral("<body><b>broken <i>rich text</body>"));
    QDomDocument document;
    QString plainText;
    const auto body = normalizer.output(document, plainText);
    if (body.namespaceURI() != QStringLiteral("http://www.w3.org/1999/xhtml")
        || plainText != QStringLiteral("broken rich text")
        || body.text() != plainText)
        return 3;

    const auto escaped = HtmlNormalizer(QStringLiteral("&lt;b&gt;literal&lt;/b&gt; <b>formatted</b>"))
                             .output(document, plainText);
    if (plainText != QStringLiteral("<b>literal</b> formatted") || escaped.text() != plainText)
        return 4;

    auto rtt = document.createElementNS(QString::fromLatin1(psiotr::OtrRtt::Namespace), QStringLiteral("rtt"));
    rtt.setAttribute(QStringLiteral("seq"), QStringLiteral("17"));
    auto insertion = document.createElementNS(QString::fromLatin1(psiotr::OtrRtt::Namespace), QStringLiteral("t"));
    insertion.appendChild(document.createTextNode(QStringLiteral("  ")));
    rtt.appendChild(insertion);
    const auto payload = psiotr::OtrRtt::encode(rtt);
    const auto decoded = psiotr::OtrRtt::decode(payload, document);
    if (payload.isEmpty() || decoded.isNull() || decoded.firstChildElement().text() != QStringLiteral("  "))
        return 5;
    if (!psiotr::OtrRtt::decode(psiotr::OtrRtt::prefix() + "<rtt xmlns='urn:xmpp:rtt:0'><body/></rtt>", document).isNull())
        return 6;
    if (!psiotr::OtrRtt::decode(payload + "<extra/>", document).isNull())
        return 7;

    using namespace psiotr::OtrRtt;
    const QcaOtr::Tlv valid { TlvType, payload };
    const QcaOtr::Tlv padding { 0, QByteArray(4, '\0') };
    const QcaOtr::Tlv unrelated { 0x1234, QByteArray("unrelated") };
    if (psiotr::OtrRtt::payload({}, { padding, valid }) != payload
        || !psiotr::OtrRtt::payload({}, { valid, valid }).isEmpty()
        || !psiotr::OtrRtt::payload({}, { valid, unrelated }).isEmpty()
        || !psiotr::OtrRtt::payload("ordinary text", { valid }).isEmpty()
        || !psiotr::OtrRtt::payload({}, { { TlvType, QByteArray("wrong version") } }).isEmpty()
        || !psiotr::OtrRtt::payload({}, { { TlvType, prefix() + QByteArray(65536, 'x') } }).isEmpty())
        return 8;

    return 0;
}
