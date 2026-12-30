// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "contactsettingsaccessor.h"
#include <QDate>
#include <QUuid>

namespace StopSpamApprovals {
inline bool expired(const QDate &last, const QDate &today) { return last.isValid() && last.daysTo(today) > 3; }

// All approvals expire together on plugin startup. Changing the generation
// invalidates offline accounts too, without retaining account handles.
struct Store {
    ContactSettingsAccessingHost *host = nullptr;
    QString generation;

    static QString key() { return QStringLiteral("approved-generation"); }

    bool save(int account, const QString &jid) const
    {
        // Room occupants have a case-sensitive resource. The contact host
        // accepts only bare JIDs. Keep occupants in the original store.
        return host && !generation.isEmpty() && !jid.isEmpty() && !jid.contains('/')
            && host->setContactOption(account, jid, key(), generation, ContactSettingsAccessingHost::Lifetime::Persistent);
    }

    bool contains(int account, const QString &jid, bool legacy) const
    {
        if (!host || jid.isEmpty() || jid.contains('/') || generation.isEmpty())
            return legacy;
        const auto value = host->contactOption(account, jid, key());
        if (value.toString() == generation)
            return true;
        if (legacy)
            save(account, jid);
        else if (value.isValid())
            remove(account, jid);
        return legacy;
    }

    void remove(int account, const QString &jid) const
    {
        if (host && !jid.isEmpty() && !jid.contains('/'))
            host->setContactOption(account, jid, key(), {});
    }
};
} // namespace StopSpamApprovals
