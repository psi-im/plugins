// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QCache>
#include <QRandomGenerator>
#include <QStringList>

namespace StopSpamChallenge {
inline bool matches(const QString &body, const QString &answer)
{
    if (body == answer)
        return true;
    // Opportunistic OTR discovery may append ASCII space/tab tags before
    // another stanza filter sees the message. Keep the configured answer
    // exact, allowing only trailing horizontal transport padding.
    if (answer.isEmpty() || !body.startsWith(answer))
        return false;
    for (auto i = answer.size(); i < body.size(); ++i) {
        const auto ch = body.at(i);
        if (ch != QLatin1Char(' ') && ch != QLatin1Char('\t'))
            return false;
    }
    return true;
}

inline QString key(const QString &id, const QString &jid)
{
    if (id.isEmpty() || id == "-1" || jid.isEmpty())
        return {};
    const auto slash = jid.indexOf('/');
    return QString::fromLatin1(id.toUtf8().toHex()) + ':' + jid.left(slash).toCaseFolded()
        + (slash < 0 ? QString() : jid.mid(slash));
}

class Questions {
    struct Entry {
        QString question;
        QStringList answers;
    };
    QList<Entry> entries;
    QCache<QString, int> pending { 2048 };

public:
    void reset(const QString &question, const QString &answer, const QString &extra)
    {
        pending.clear();
        entries.clear();
        if (!question.trimmed().isEmpty() && !answer.trimmed().isEmpty())
            entries.append(Entry { question, { answer } });
        QStringList block;
        for (const auto &line : (extra + '\n').split('\n')) {
            if (!line.trimmed().isEmpty()) {
                block.append(line);
                continue;
            }
            if (block.size() >= 2) {
                const QString prompt = block.takeFirst();
                auto it = entries.begin();
                while (it != entries.end() && it->question != prompt)
                    ++it;
                if (it == entries.end())
                    entries.append(Entry { prompt, block });
                else
                    it->answers += block;
            }
            block.clear();
        }
    }

    QString prompt(const QString &peer)
    {
        if (entries.isEmpty() || peer.isEmpty())
            return {};
        if (auto *index = pending.object(peer))
            return entries.at(*index).question;
        const int index = QRandomGenerator::global()->bounded(int(entries.size()));
        pending.insert(peer, new int(index));
        return entries.at(index).question;
    }

    bool accept(const QString &peer, const QString &body)
    {
        const auto *index = pending.object(peer);
        if (!index)
            return false;
        for (const auto &answer : entries.at(*index).answers) {
            if (matches(body, answer)) {
                pending.remove(peer);
                return true;
            }
        }
        return false;
    }
};
} // namespace StopSpamChallenge
