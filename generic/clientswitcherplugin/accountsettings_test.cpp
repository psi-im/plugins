// SPDX-License-Identifier: GPL-2.0-or-later
#include "accountsettings.h"

int main()
{
    AccountSettings first, second, shared, defaults;
    first.account_id = "alice";
    first.client_name = "Alice";
    second.account_id = "bob";
    second.os_name = "Other OS";
    shared.account_id = "all";
    shared.os_name = "Shared OS";
    shared.client_name = "Shared Client";
    shared.client_version = "1.2";
    shared.lock_time_requ = true;
    defaults.account_id = "default";

    const auto saved = AccountSettings::serialize({ &first, &second, &shared, &defaults });
    if (saved.size() != 3 || !defaults.versionInfo().isEmpty())
        return 1;
    AccountSettings a(saved.at(0)), b(saved.at(1)), common(saved.at(2));
    const QList<AccountSettings *> profiles { &a, &b, &common };
    for (const auto &id : { first.account_id, second.account_id, defaults.account_id }) {
        auto *active = AccountSettings::find(profiles, id, true);
        if (active != &common || !active->lock_time_requ || active->versionInfo() != shared.versionInfo())
            return 2;
    }
    if (AccountSettings::find(profiles, first.account_id, false) != &a || a.client_name != first.client_name
        || a.versionInfo().contains("os-name"))
        return 3;
    if (AccountSettings::find(profiles, second.account_id, false) != &b || b.os_name != second.os_name
        || b.versionInfo().contains("client-name"))
        return 4;
    if (AccountSettings::find(profiles, defaults.account_id, false) || AccountSettings::serialize(profiles) != saved)
        return 5;
    common.caps_node = "   ";
    if (common.versionInfo().contains("caps-node") || common.versionInfo().contains("caps-version"))
        return 6;
    common.caps_node = "https://client.test/caps";
    if (common.versionInfo().value("caps-node").toString() != common.caps_node)
        return 7;
    return 0;
}
