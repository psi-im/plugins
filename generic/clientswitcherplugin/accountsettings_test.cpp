// SPDX-License-Identifier: GPL-2.0-or-later
#include "accountsettings.h"
#include "versionerror.h"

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
    AccountSettings legacy("acc_id=all;l_req=ignore");
    if (legacy.versionMode(false) != AccountSettings::RespIgnore || legacy.versionMode(true) != AccountSettings::RespIgnore)
        return 8;
    legacy.response_mode = AccountSettings::RespAllow;
    const auto rooms = AccountSettings::serialize({ &legacy });
    if (rooms.size() != 1)
        return 9;
    AccountSettings restored(rooms.first());
    if (restored.versionMode(false) != AccountSettings::RespAllow || restored.versionMode(true) != AccountSettings::RespIgnore)
        return 10;
    restored.room_mode = AccountSettings::RespNotImpl;
    if (AccountSettings(restored.toString()).versionMode(true) != AccountSettings::RespNotImpl)
        return 11;
    QDomDocument doc, response;
    auto iq = doc.createElement("iq");
    iq.setAttribute("id", "abc");
    iq.setAttribute("from", "room@example.org/nick");
    iq.appendChild(doc.createElementNS("jabber:iq:version", "query"));
    const auto error = versionError(iq, response);
    if (error.attribute("id") != "abc" || error.attribute("type") != "error"
        || error.attribute("to") != iq.attribute("from") || !error.text().isEmpty()
        || error.firstChildElement().namespaceURI() != "jabber:iq:version"
        || error.firstChildElement("error").firstChildElement().tagName() != "feature-not-implemented")
        return 12;
    if (common.discoInfo() != common.versionInfo())
        return 13;
    common.room_mode = AccountSettings::RespIgnore;
    const auto masked = common.discoInfo();
    if (masked.value("client-name").toString() != "XMPP" || masked.value("caps-node").toString() != "https://xmpp.org/")
        return 14;
    for (const auto *key : { "client-version", "os-name", "os-version" }) {
        const auto value = masked.value(key).toString();
        if (value.isNull() || !value.isEmpty())
            return 15;
    }
    common.response_mode = AccountSettings::RespNotImpl;
    common.room_mode = AccountSettings::RespAllow;
    if (common.discoInfo() != masked)
        return 16;
    const auto allowed = versionResult(iq, response, common.versionInfo());
    const auto query = allowed.firstChildElement("query");
    if (allowed.attribute("to") != iq.attribute("from") || query.firstChildElement("name").text() != "Shared Client"
        || query.firstChildElement("version").text() != "1.2" || query.firstChildElement("os").text() != "Shared OS")
        return 17;

    auto result = doc.createElement("iq");
    result.setAttribute("type", "result");
    auto disco = doc.createElementNS("http://jabber.org/protocol/disco#info", "query");
    result.appendChild(disco);
    auto identity = doc.createElement("identity");
    identity.setAttribute("category", "client");
    identity.setAttribute("name", "XMPP");
    disco.appendChild(identity);
    protectDiscoResult(result);
    if (result.attribute("type") != "result" || !disco.hasChildNodes())
        return 18;
    disco.setAttribute("node", "old#hash");
    auto os = doc.createElement("field");
    os.setAttribute("var", "os");
    disco.appendChild(os);
    protectDiscoResult(result);
    if (result.attribute("type") != "error" || disco.hasChildNodes() || disco.attribute("node") != "old#hash"
        || result.firstChildElement("error").firstChildElement().tagName() != "item-not-found")
        return 19;
    return 0;
}
