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
    using StopSpamChallenge::key;
    const auto a = key("first", "user@example.org");
    const auto b = key("second", "user@example.org");
    if (a == b || a != key("first", "USER@example.org") || !key("-1", "user").isEmpty()
        || key("first", "room/Nick") == key("first", "room/nick"))
        return 4;
    StopSpamChallenge::Questions questions;
    questions.reset("2+3?", "5", "2+3?\nfive\n\n3+4?\n7\nseven");
    const auto prompt = questions.prompt(a);
    const bool first = prompt == "2+3?";
    if ((!first && prompt != "3+4?") || questions.prompt(a) != prompt
        || questions.accept(b, "5") || questions.accept(b, "7") || questions.accept(a, first ? "7" : "5")
        || !questions.accept(a, first ? "five" : "seven") || questions.accept(a, first ? "5" : "7"))
        return 5;
    questions.reset("original", "5", "");
    if (questions.prompt(b) != "original" || !questions.accept(b, "5" + otr))
        return 6;
    return 0;
}
