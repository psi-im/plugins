/*
 * SPDX-FileCopyrightText: 2026 Sergei Ilinykh
 * SPDX-License-Identifier: MIT
 */

#include "htmlnormalizer.h"
#include "otrmessaging.h"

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
    const auto body = normalizer.output(document, &plainText);
    if (body.namespaceURI() != QStringLiteral("http://www.w3.org/1999/xhtml")
        || plainText != QStringLiteral("broken rich text")
        || body.text() != plainText)
        return 3;

    const auto escaped = HtmlNormalizer(QStringLiteral("&lt;b&gt;literal&lt;/b&gt; <b>formatted</b>"))
                             .output(document, &plainText);
    if (plainText != QStringLiteral("<b>literal</b> formatted") || escaped.text() != plainText)
        return 4;

    return 0;
}
