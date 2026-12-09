// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>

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
} // namespace StopSpamChallenge
