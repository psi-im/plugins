/*
 * clientswitcherplugin.cpp - Client Switcher plugin
 * Copyright (C) 2010  Aleksey Andreev
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * You can also redistribute and/or modify this program under the
 * terms of the Psi License, specified in the accompanied COPYING
 * file, as published by the Psi Project; either dated January 1st,
 * 2005, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 */

// #include <QtCore>
// #include <QDomDocument>
#include <QMetaObject>

#include "clientswitcherplugin.h"
#include "versionerror.h"

#define constPluginShortName "clientswitcher"
#define constPluginName "Client Switcher Plugin"
#define constForAllAcc "for_all_acc"
#define constAccSettingList "accsettlist"

ClientSwitcherPlugin::ClientSwitcherPlugin() :
    psiOptions(nullptr), psiInfo(nullptr), psiAccount(nullptr), psiAccountCtl(nullptr), enabled(false),
    for_all_acc(false), def_os_name(""), def_client_name(""), def_client_version(""), def_caps_node("")

{
    settingsList.clear();
    os_presets.clear();
    client_presets.clear();
}

ClientSwitcherPlugin::~ClientSwitcherPlugin()
{
    // disable();
}

QString ClientSwitcherPlugin::name() const { return constPluginName; }

bool ClientSwitcherPlugin::enable()
{
    if (!psiOptions)
        return false;
    enabled = true;

    os_presets = { { "Windows", "95" },
                   { "Windows", "98" },
                   { "Windows", "ME" },
                   { "Windows", "2000" },
                   { "Windows", "XP" },
                   { "Windows", "2003" },
                   { "Windows", "2008" },
                   { "Windows", "Vista" },
                   { "Windows", "7" },
                   { "Windows", "10" },
                   { "Arch" },
                   { "Debian GNU/Linux", "6.0.1 (squeeze)" },
                   { "Ubuntu", "10.04.2 LTS" },
                   { "RFRemix", "14.1 (Laughlin)" },
                   { "openSUSE", "11.4" },
                   { "Gentoo Base System", "2.0.3" },
                   { "Mac OS X" },
                   { "Mac OS X", "10.6" },
                   { "Android OS", "2.3.6 (build XXLB1)" },
                   { "Plan9" },
                   { "Solaris" },
                   { "FreeBSD" },
                   { "NetBSD" },
                   { "OpenBSD" },
                   { "Nokia5130c-2", "07.91" },
                   { "SonyEricssonW580i", "R8BE001" } };

    client_presets.clear();
    client_presets << ClientStruct("Bombus", "0.7.1429M-Zlib", "http://bombus-im.org/java");
    client_presets << ClientStruct("Gajim", "0.12.5", "https://gajim.org");
    client_presets << ClientStruct("Mcabber", "0.9.10", "http://mcabber.com/caps");
    client_presets << ClientStruct("Miranda", "0.9.16.0", "http://miranda-im.org/caps");
    client_presets << ClientStruct("Pidgin", "2.8.0", "http://pidgin.im");
    client_presets << ClientStruct("Psi", "0.14", "https://psi-im.org/caps");
    client_presets << ClientStruct("QIP Infium", "9034", "http://qip.ru/caps");
    client_presets << ClientStruct("qutIM", "0.2", "http://qutim.org");
    client_presets << ClientStruct("Swift", "1.0", "http://swift.im");
    client_presets << ClientStruct("Talisman", "0.1.1.15", "http://jabrvista.net.ru");
    client_presets << ClientStruct("Tkabber", "0.11.1", "http://tkabber.jabber.ru");
    client_presets << ClientStruct("Talkonaut", "1.0.0.84", "http://www.google.com/xmpp/client/caps");
    client_presets << ClientStruct(QString::fromUtf8("Я.Онлайн"), "3.2.0.8873", "yandex-webchat");
    // Флаг "для всех аккаунтов"
    for_all_acc = psiOptions->getPluginOption(constForAllAcc, QVariant(false)).toBool();
    // Получаем настройки аккаунтов
    QStringList sett_list = psiOptions->getPluginOption(constAccSettingList, QVariant()).toStringList();
    // Формируем структуры
    int cnt = sett_list.size();
    for (int i = 0; i < cnt; i++) {
        AccountSettings *as = new AccountSettings(sett_list.at(i));
        if (as) {
            if (as->isValid())
                settingsList.push_back(as);
            else
                delete as;
        }
    }

    // Also cover accounts already online when the plugin is enabled.
    setNewCaps(-1);
    return true;
}

bool ClientSwitcherPlugin::disable()
{
    if (!enabled)
        return true;

    while (settingsList.size() != 0) {
        AccountSettings *as = settingsList.takeLast();
        if (as)
            delete as;
    }

    for (int i = 0;; i++) {
        QString id = psiAccount->getId(i);
        if (id == "-1")
            break;
        psiAccountCtl->setClientVersionInfo(i, { });
    }

    enabled = false;
    return true;
}

QWidget *ClientSwitcherPlugin::options()
{
    if (!enabled) {
        return nullptr;
    }
    QWidget *optionsWid = new QWidget();
    ui_options.setupUi(optionsWid);
    // Заполняем виджет пресетов ОС
    ui_options.cb_ospreset->addItem("default", "default");
    ui_options.cb_ospreset->addItem("user defined", "user");
    int cnt = os_presets.size();
    for (int i = 0; i < cnt; i++) {
        ui_options.cb_ospreset->addItem(QString("%1 %2").arg(os_presets.at(i).name, os_presets.at(i).version));
    }
    // Заполняем виджет пресетов клиента
    ui_options.cb_clientpreset->addItem("default", "default");
    ui_options.cb_clientpreset->addItem("user defined", "user");
    cnt = client_presets.size();
    for (int i = 0; i < cnt; i++) {
        ui_options.cb_clientpreset->addItem(client_presets.at(i).name);
    }

    //--
#if QT_VERSION < QT_VERSION_CHECK(6, 7, 0)
    connect(ui_options.cb_allaccounts, &QCheckBox::stateChanged, this, &ClientSwitcherPlugin::enableAccountsList);
#else
    connect(ui_options.cb_allaccounts, &QCheckBox::checkStateChanged, this, &ClientSwitcherPlugin::enableAccountsList);
#endif
    // TODO: update after stopping support of Ubuntu Xenial:
    connect(ui_options.cb_accounts, SIGNAL(currentIndexChanged(int)), this, SLOT(restoreOptionsAcc(int)));
    connect(ui_options.cb_ospreset, SIGNAL(currentIndexChanged(int)), this, SLOT(enableOsParams(int)));
    connect(ui_options.cb_clientpreset, SIGNAL(currentIndexChanged(int)), this, SLOT(enableClientParams(int)));
    restoreOptions();

    return optionsWid;
}

void ClientSwitcherPlugin::applyOptions()
{
    // Аккаунт
    const bool for_all_acc_old = for_all_acc;
    const bool shared = ui_options.cb_allaccounts->isChecked();

    int acc_index = ui_options.cb_accounts->currentIndex();
    if (acc_index == -1 && !shared)
        return;
    for_all_acc = shared;
    const QString acc_id = shared ? QStringLiteral("all") : ui_options.cb_accounts->itemData(acc_index).toString();
    AccountSettings *as = getAccountSetting(acc_id);
    if (!as) {
        as             = new AccountSettings();
        as->account_id = acc_id;
        settingsList.push_back(as);
    }

    const auto previous = as->toString();
    as->room_mode = ui_options.roomMode->currentIndex();
    as->response_mode = ui_options.cmb_lockrequ->currentIndex();
    as->lock_time_requ = ui_options.cb_locktimerequ->isChecked();
    // Наименование ОС
    if (ui_options.cb_ospreset->currentIndex() == 0) {
        as->os_name    = QString();
        as->os_version = QString();
    } else {
        as->os_name    = ui_options.le_osname->text().trimmed();
        as->os_version = ui_options.le_osversion->text().trimmed();
    }
    // Клиент
    if (ui_options.cb_clientpreset->currentIndex() == 0) {
        as->client_name    = QString();
        as->client_version = QString();
        as->caps_node      = QString();
    } else {
        // Название клиента
        as->client_name = ui_options.le_clientname->text().trimmed();
        // Версия клиента
        as->client_version = ui_options.le_clientversion->text().trimmed();
        // Caps node клиента
        as->caps_node = ui_options.le_capsnode->text().trimmed();
    }
    // Сохраняем опции
    psiOptions->setPluginOption(constForAllAcc, QVariant(for_all_acc));
    psiOptions->setPluginOption(constAccSettingList, AccountSettings::serialize(settingsList));
    // Apply the effective version information to every affected account.
    if (for_all_acc != for_all_acc_old || previous != as->toString()) {
        if (!for_all_acc && !for_all_acc_old) {
            int acc = getAccountById(acc_id);
            if (acc != -1)
                QMetaObject::invokeMethod(this, "setNewCaps", Qt::QueuedConnection, Q_ARG(int, acc));
        } else {
            QMetaObject::invokeMethod(this, "setNewCaps", Qt::QueuedConnection, Q_ARG(int, -1));
        }
    }
}

void ClientSwitcherPlugin::restoreOptions()
{
    // Заполняем флаг "для всех аккаунтов"
    ui_options.cb_allaccounts->setChecked(for_all_acc);
    // Заполняем виджет аккаунтов
    ui_options.cb_accounts->clear();
    if (!psiAccount)
        return;
    int cnt = 0;
    for (int i = 0;; i++) {
        QString id = psiAccount->getId(i);
        if (id == "-1")
            break;
        if (!id.isEmpty()) {
            QString name = psiAccount->getName(i);
            if (name.isEmpty())
                name = "?";
            ui_options.cb_accounts->addItem(QString("%1 (%2)").arg(name, psiAccount->getJid(i)), QVariant(id));
            cnt++;
        }
    }
    int acc_idx = -1;
    if (cnt > 0) {
        if (!for_all_acc)
            acc_idx = 0;
    }
    ui_options.cb_accounts->setCurrentIndex(acc_idx);
    //--
    restoreOptionsAcc(acc_idx);
}

//-- OptionAccessor -------------------------------------------------

void ClientSwitcherPlugin::setOptionAccessingHost(OptionAccessingHost *host) { psiOptions = host; }

void ClientSwitcherPlugin::optionChanged(const QString & /*option*/) { }

// ----------------------- StanzaFilter ------------------------------
bool ClientSwitcherPlugin::incomingStanza(int account, const QDomElement &iq)
{
    if (!enabled || !psiAccount || iq.tagName() != "iq" || iq.attribute("type") != "get")
        return false;
    const auto query = iq.firstChildElement();
    if (query.tagName() != "query" || query.namespaceURI() != "jabber:iq:version")
        return false;
    const auto *profile = AccountSettings::find(settingsList, psiAccount->getId(account), for_all_acc);
    if (!profile)
        return false;

    const auto from = iq.attribute("from");
    const auto bare = from.section('/', 0, 0);
    const bool room = contacts && (contacts->isConference(account, bare) || contacts->isPrivate(account, from)
                                   || !contacts->mucNick(account, bare).isEmpty());
    const int mode = profile->versionMode(room);
    if (mode == AccountSettings::RespAllow) {
        if (!profile->privateDisco())
            return false;
        // Only the explicitly allowed class gets the configured version.
        QVariantMap info { { "client-name", def_client_name }, { "client-version", def_client_version },
                           { "os-name", def_os_name }, { "os-version", def_os_version } };
        const auto overrides = profile->versionInfo();
        for (auto it = overrides.cbegin(); it != overrides.cend(); ++it)
            if (!it.value().toString().isNull())
                info.insert(it.key(), it.value());
        QDomDocument doc;
        if (senderHost)
            senderHost->sendStanza(account, versionResult(iq, doc, info));
        return true;
    }
    if (mode == AccountSettings::RespNotImpl && senderHost) {
        QDomDocument doc;
        senderHost->sendStanza(account, versionError(iq, doc));
    }
    return true;
}

bool ClientSwitcherPlugin::outgoingStanza(int account, QDomElement &stanza)
{
    if (!enabled)
        return false;
    auto *as = AccountSettings::find(settingsList, psiAccount->getId(account), for_all_acc);
    if (!as)
        return false;

    if (stanza.tagName() == "iq" && stanza.attribute("type") == "result") {
        if (as->privateDisco())
            protectDiscoResult(stanza);
        auto        s_child = stanza.firstChildElement();
        while (!s_child.isNull()) {
            if (s_child.tagName() == "time") {
                QString xmlns_str = s_child.namespaceURI();
                if (xmlns_str == "urn:xmpp:time") {
                    if (as->lock_time_requ) {
                        QDomDocument xmldoc = stanza.ownerDocument();
                        // Отклонение запроса, как будто не реализовано
                        stanza.setAttribute("type", "error");
                        QDomNode q_child = s_child.firstChild();
                        while (!q_child.isNull()) {
                            s_child.removeChild(q_child);
                            q_child = s_child.firstChild();
                        }
                        QDomElement err = xmldoc.createElement("error");
                        err.setAttribute("type", "cancel");
                        err.setAttribute("code", "501");
                        stanza.appendChild(err);
                        QDomElement not_imp
                            = xmldoc.createElementNS("urn:ietf:params:xml:ns:xmpp-stanzas", "feature-not-implemented");
                        err.appendChild(not_imp);
                    }
                }
            }
            s_child = s_child.nextSiblingElement();
        }
    }
    return false;
}

QString ClientSwitcherPlugin::pluginInfo()
{
    return tr("The plugin is intended for substitution of the client version, his name and operating system type.\n"
              "You can specify the version of the client and OS or to select them from the preset list.\n");
}

// ----------------------- ApplicationInfoAccessor ------------------------------
void ClientSwitcherPlugin::setApplicationInfoAccessingHost(ApplicationInfoAccessingHost *host)
{
    psiInfo = host;
    if (psiInfo) {
        // def_os_name = ;
        def_client_name    = psiInfo->appName();
        def_client_version = psiInfo->appVersion();
        def_caps_node      = psiInfo->appCapsNode();
        def_os_name        = psiInfo->appOsName();
        def_os_version     = psiInfo->appOsVersion();
    }
}

// ----------------------- AccountInfoAccessing ------------------------------
void ClientSwitcherPlugin::setAccountInfoAccessingHost(AccountInfoAccessingHost *host) { psiAccount = host; }

// ----------------------- PsiAccountController ----------------------------------
void ClientSwitcherPlugin::setPsiAccountControllingHost(PsiAccountControllingHost *host)
{
    psiAccountCtl = host;

    psiAccountCtl->subscribeBeforeLogin(this, [this](int accountId) { updateInfo(accountId); });
}

// ----------------------- Private ------------------------------

int ClientSwitcherPlugin::getOsTemplateIndex(const QString &os_name, const QString &os_version)
{
    if (os_name.isEmpty())
        return 0; // default
    int cnt = os_presets.size();
    for (int i = 0; i < cnt; i++) {
        if (os_name == os_presets.at(i).name && os_version == os_presets.at(i).version) {
            i += 2; // Т.к. впереди default и user defined
            return i;
        }
    }
    return 1; // user defined
}

int ClientSwitcherPlugin::getClientTemplateIndex(const QString &cl_name, const QString &cl_ver, const QString &cp_node)
{
    if (cl_name.isEmpty() && cl_ver.isEmpty() && cp_node.isEmpty())
        return 0; // default
    int cnt = client_presets.size();
    for (int i = 0; i < cnt; i++) {
        if (cl_name == client_presets.at(i).name && cl_ver == client_presets.at(i).version) {
            if (cp_node == client_presets.at(i).caps_node) {
                i += 2; // есть еще default и user defined
                return i;
            }
        }
    }
    return 1; // user defined
}

int ClientSwitcherPlugin::getAccountById(const QString &acc_id)
{
    if (!psiAccount || acc_id.isEmpty())
        return -1;
    for (int i = 0;; i++) {
        QString id = psiAccount->getId(i);
        if (id == "-1")
            break;
        if (id == acc_id)
            return i;
    }
    return -1;
}

AccountSettings *ClientSwitcherPlugin::getAccountSetting(const QString &acc_id)
{
    return AccountSettings::find(settingsList, acc_id, false);
}

bool ClientSwitcherPlugin::updateInfo(int account)
{
    if (!enabled || !psiAccount || !psiAccountCtl)
        return false;

    const QString id = psiAccount->getId(account);
    if (id == "-1")
        return false;
    if (id.isEmpty())
        return true;

    const auto *profile = AccountSettings::find(settingsList, id, for_all_acc);
    // Iris republishes the current presence when the disco payload changes.
    // Reapplying the status here would also reset per-resource status details.
    psiAccountCtl->setClientVersionInfo(account, profile ? profile->discoInfo() : QVariantMap {});
    return true;
}

void ClientSwitcherPlugin::setNewCaps(int account)
{
    if (account >= 0) {
        updateInfo(account);
        return;
    }
    for (int i = 0; updateInfo(i); ++i) { }
}

// ----------------------- Slots ------------------------------
void ClientSwitcherPlugin::enableAccountsList(int all_acc_mode)
{
    const bool shared = all_acc_mode == Qt::Checked;
    ui_options.cb_accounts->setEnabled(!shared);
    if (!shared && ui_options.cb_accounts->currentIndex() < 0 && ui_options.cb_accounts->count())
        ui_options.cb_accounts->setCurrentIndex(0);
    restoreOptionsAcc(ui_options.cb_accounts->currentIndex());
}

void ClientSwitcherPlugin::restoreOptionsAcc(int acc_index)
{
    // Блокировка виджета акка, при установленной галке "для всех акков"
    bool all_acc_flag = ui_options.cb_allaccounts->isChecked();
    ui_options.cb_accounts->setEnabled(!all_acc_flag);
    //--
    if (all_acc_flag || acc_index >= 0) {
        QString acc_id;
        if (!all_acc_flag) {
            acc_id = ui_options.cb_accounts->itemData(acc_index).toString();
        } else {
            acc_id = "all";
        }
        if (!acc_id.isEmpty()) {
            AccountSettings *as = getAccountSetting(acc_id);
            if (!as) {
                as             = new AccountSettings(); // Сразу заполняется дефолтными настройками
                as->account_id = acc_id;
                settingsList.push_back(as);
            }
            // Блокировка запроса версии
            ui_options.roomMode->setEnabled(true);
            ui_options.roomMode->setCurrentIndex(as->room_mode);
            ui_options.gb_os->setEnabled(true);
            ui_options.gb_client->setEnabled(true);
            ui_options.cmb_lockrequ->setCurrentIndex(as->response_mode);
            // Блокировка запроса времени
            ui_options.cb_locktimerequ->setChecked(as->lock_time_requ);
            // Виджет шаблона ОС
            QString os_name    = as->os_name;
            QString os_version = as->os_version;
            int     os_templ   = getOsTemplateIndex(os_name, os_version);
            ui_options.cb_ospreset->setCurrentIndex(os_templ);
            // Название ОС
            ui_options.le_osname->setText(os_name);
            ui_options.le_osversion->setText(os_version);
            // Виджет шаблона клиента
            QString cl_name  = as->client_name;
            QString cl_ver   = as->client_version;
            QString cp_node  = as->caps_node;
            int     cl_templ = getClientTemplateIndex(cl_name, cl_ver, cp_node);
            ui_options.cb_clientpreset->setCurrentIndex(cl_templ);
            // Название клиента
            ui_options.le_clientname->setText(cl_name);
            // Версия клиента
            ui_options.le_clientversion->setText(cl_ver);
            // Caps node клиента
            ui_options.le_capsnode->setText(cp_node);
            // Блокировка/снятие блокировки виджетов
            ui_options.cmb_lockrequ->setEnabled(true);
            enableOsParams(os_templ);
            enableClientParams(cl_templ);
            return;
        }
    }
    // Блокировка виджетов при отсутствии валидного акка
    ui_options.cmb_lockrequ->setCurrentIndex(AccountSettings::RespAllow);
    ui_options.roomMode->setEnabled(false);
    ui_options.cmb_lockrequ->setEnabled(false);
    ui_options.cb_ospreset->setCurrentIndex(0);
    ui_options.gb_os->setEnabled(false);
    ui_options.cb_clientpreset->setCurrentIndex(0);
    ui_options.gb_client->setEnabled(false);
    enableOsParams(0);
    enableClientParams(0);
}

void ClientSwitcherPlugin::enableOsParams(int mode)
{
    if (mode == 1) { // user defined
        ui_options.le_osname->setEnabled(true);
        ui_options.le_osversion->setEnabled(true);
    } else {
        if (mode == 0) { // default os
            ui_options.le_osname->setText(def_os_name);
            ui_options.le_osversion->setText(def_os_version);
        } else {
            int pres_index = mode - 2;
            if (pres_index >= 0 && pres_index < os_presets.size()) {
                ui_options.le_osname->setText(os_presets.at(pres_index).name);
                ui_options.le_osversion->setText(os_presets.at(pres_index).version);
            }
        }
        ui_options.le_osname->setEnabled(false);
        ui_options.le_osversion->setEnabled(false);
    }
}

void ClientSwitcherPlugin::enableClientParams(int mode)
{
    if (mode == 1) { // user defined
        ui_options.le_clientname->setEnabled(true);
        ui_options.le_clientversion->setEnabled(true);
        ui_options.le_capsnode->setEnabled(true);
    } else {
        if (mode == 0) { // default client
            ui_options.le_clientname->setText(def_client_name);
            ui_options.le_clientversion->setText(def_client_version);
            ui_options.le_capsnode->setText(def_caps_node);
        } else {
            int pres_index = mode - 2;
            if (pres_index >= 0 && pres_index < client_presets.size()) {
                ui_options.le_clientname->setText(client_presets.at(pres_index).name);
                ui_options.le_clientversion->setText(client_presets.at(pres_index).version);
                ui_options.le_capsnode->setText(client_presets.at(pres_index).caps_node);
            }
        }
        ui_options.le_clientname->setEnabled(false);
        ui_options.le_clientversion->setEnabled(false);
        ui_options.le_capsnode->setEnabled(false);
    }
}
