// SPDX-License-Identifier: GPL-2.0-or-later
#include "challengeanswer.h"

int main()
{
    using StopSpamChallenge::matches;
    const auto answer = QStringLiteral("TEST");
    const auto otr = QStringLiteral(" \t  \t\t\t\t \t \t \t    \t\t  \t   \t\t  \t\t");
    if (!matches(answer, answer) || !matches(answer + otr, answer)
        || !matches(answer + QString(84, QLatin1Char(' ')), answer)
        || !matches(QStringLiteral("two words \t"), QStringLiteral("two words")))
        return 1;
    if (matches(QStringLiteral("test"), answer) || matches(QStringLiteral(" TEST"), answer)
        || matches(QStringLiteral("TE ST"), answer) || matches(QStringLiteral("TEST extra"), answer)
        || matches(QStringLiteral("TEST\n"), answer) || matches(QStringLiteral(" \t"), QString()))
        return 2;
    if (!matches(QStringLiteral("answer with space \t"), QStringLiteral("answer with space "))
        || matches(QStringLiteral("answer with space"), QStringLiteral("answer with space ")))
        return 3;
    return 0;
}
