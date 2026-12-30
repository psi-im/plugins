// SPDX-License-Identifier: GPL-2.0-or-later
#include "challengeanswer.h"
#include "approvals.h"
#include "historynote.h"

struct Notes : HistoryAccessingHost {
    int count = 0;
    bool appendTemporaryNote(int account, const QString &jid, const QString &text, int ttl) override
    {
        ++count;
        return account == 7 && jid == "peer@example.org" && text == "blocked" && ttl == 604800;
    }
};
#include <QMap>

struct Host : ContactSettingsAccessingHost {
    QMap<QPair<int, QString>, QVariant> entries;
    QVariant contactOption(int account, const QString &jid, const QString &) const override
    {
        return entries.value({ account, jid });
    }
    bool setContactOption(int account, const QString &jid, const QString &, const QVariant &value,
                          Lifetime lifetime, qint64) override
    {
        if (!value.isValid())
            entries.remove({ account, jid });
        else if (lifetime == Lifetime::Persistent)
            entries.insert({ account, jid }, value);
        else
            return false;
        return true;
    }
};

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
    Host host;
    StopSpamApprovals::Store store { &host, "first" };
    const QString jid = "peer@example.org";
    if (!store.contains(1, jid, true) || !store.contains(1, jid, false) || store.contains(2, jid, false))
        return 7;
    if (store.save(1, "room/Nick") || !store.contains(1, "room/Nick", true) || store.contains(1, "room/nick", false))
        return 8;
    const QDate start(2026, 12, 30);
    if (StopSpamApprovals::expired(start, start.addDays(3)) || !StopSpamApprovals::expired(start, start.addDays(4)))
        return 9;
    store.generation = "second";
    if (store.contains(1, jid, false) || !host.entries.isEmpty() || !store.save(2, jid))
        return 10;
    store.remove(2, jid);
    if (store.contains(2, jid, false))
        return 11;
    store.host = nullptr;
    if (!store.contains(1, jid, true) || store.save(1, jid))
        return 12;
    Notes notes;
    QDomDocument doc;
    auto stanza = doc.createElement("message");
    stanza.setAttribute("from", jid + "/phone");
    if (!StopSpamHistory::record(&notes, 7, stanza, "blocked") || StopSpamHistory::record(nullptr, 7, stanza, "blocked"))
        return 13;
    for (const auto &name : { "no-store", "no-permanent-store" }) {
        const auto hint = stanza.appendChild(doc.createElementNS("urn:xmpp:hints", name));
        if (StopSpamHistory::record(&notes, 7, stanza, "blocked"))
            return 14;
        stanza.removeChild(hint);
    }
    return notes.count == 1 ? 0 : 15;
}
