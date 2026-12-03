/*
 * SPDX-FileCopyrightText: 2026 Sergei Ilinykh
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "htmlnormalizer.h"

#include <QDomDocument>
#include <QDomElement>
#include <QTextDocument>

#include <utility>

HtmlNormalizer::HtmlNormalizer(QString html) : input_(std::move(html)) { }

QDomElement HtmlNormalizer::output(QDomDocument &target, QString &plainText) const
{
    QTextDocument richText;
    richText.setHtml(input_);
    plainText = richText.toPlainText();

    QDomDocument normalized;
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    const bool parsed = normalized.setContent(richText.toHtml());
#else
    const auto parseResult
        = normalized.setContent(richText.toHtml(), QDomDocument::ParseOption::UseNamespaceProcessing);
    const bool parsed = static_cast<bool>(parseResult);
#endif
    const QDomElement sourceBody = parsed ? normalized.documentElement().firstChildElement(QStringLiteral("body"))
                                          : QDomElement();
    QDomElement body = target.createElementNS(QStringLiteral("http://www.w3.org/1999/xhtml"), QStringLiteral("body"));
    if (sourceBody.isNull()) {
        body.appendChild(target.createTextNode(plainText));
        return body;
    }

    for (QDomNode node = sourceBody.firstChild(); !node.isNull(); node = node.nextSibling())
        body.appendChild(target.importNode(node, true));
    return body;
}
