// SPDX-License-Identifier: GPL-2.0-or-later
#include "model.h"

struct Host : ContactSettingsAccessingHost {
    QMap<QPair<int, QString>, QVariant> values;
    QVariant contactOption(int id, const QString &jid, const QString &) const override { return values.value({id, jid}); }
    bool setContactOption(int id, const QString &jid, const QString &, const QVariant &value,
                          Lifetime lifetime, qint64) override
    {
        if (lifetime != Lifetime::Persistent)
            return false;
        if (value.isValid())
            values.insert({id, jid}, value);
        else
            values.remove({id, jid});
        return true;
    }
};

int main()
{
    Host host;
    const QString jid = "a+b@example.org", other = "other@example.org";
    Model model({jid, "room@example.org/Nick"}, {"sound.wav"}, {"true"});
    if (!model.watched(nullptr, 1, jid) || model.watched(nullptr, 1, "ab@example.org")
        || !model.watched(&host, 1, "room@example.org/Nick") || model.soundByJid(jid) != "sound.wav")
        return 1;
    if (!model.setOverride(&host, 1, jid, false) || model.watched(&host, 1, jid) || !model.watched(&host, 2, jid))
        return 2;
    if (!model.setOverride(&host, 1, jid, true) || !host.values.isEmpty() || model.setOverride(&host, 1, jid + "/r", true))
        return 3;
    if (!model.setOverride(&host, 2, other, true) || !model.watched(&host, 2, other)
        || model.watched(&host, 1, other) || model.getWatchedJids().contains(other))
        return 4;
    return 0;
}
