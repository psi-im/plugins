/*
 * redirectplugin.h - plugin
 * Copyright (C) 2013  Sergey Ilinykh
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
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

#ifndef REDIRECTORPLUGIN_H
#define REDIRECTORPLUGIN_H

#include "accountinfoaccessor.h"
#include "directmessageaccessor.h"
#include "optionaccessor.h"
#include "plugininfoprovider.h"
#include "psiplugin.h"
#include "ui_options.h"

#include <QHash>
#include <QPointer>
#include <QQueue>
#include <QSet>

class Redirector : public QObject,
                   public PsiPlugin,
                   public OptionAccessor,
                   public AccountInfoAccessor,
                   public DirectMessageAccessor,
                   public PluginInfoProvider {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "com.psi-plus.Redirector" FILE "psiplugin.json")
    Q_INTERFACES(PsiPlugin OptionAccessor AccountInfoAccessor DirectMessageAccessor PluginInfoProvider)

public:
    QString name() const override { return QStringLiteral("Redirector Plugin"); }
    QWidget *options() override;
    bool enable() override;
    bool disable() override;
    void applyOptions() override;
    void restoreOptions() override;
    void setOptionAccessingHost(OptionAccessingHost *host) override { optionsHost_ = host; }
    void optionChanged(const QString &) override { }
    void setAccountInfoAccessingHost(AccountInfoAccessingHost *host) override { accounts_ = host; }
    void setDirectMessageAccessingHost(DirectMessageAccessingHost *host) override { messages_ = host; }
    void incomingDirectMessage(int account, const PluginDirectMessage &message) override;
    QString pluginInfo() override;

private:
    struct Route {
        QString peer;
        QString outgoingId;
        bool encrypted;
    };
    void clearRoutes();
    void setConfiguration(const QString &accountId, const QString &target);
    void remember(const QString &key);
    static QString bare(const QString &jid) { return jid.section(QLatin1Char('/'), 0, 0); }

    OptionAccessingHost *optionsHost_ = nullptr;
    AccountInfoAccessingHost *accounts_ = nullptr;
    DirectMessageAccessingHost *messages_ = nullptr;
    QPointer<QWidget> options_;
    Ui::Options ui_;
    bool enabled_ = false;
    QString accountId_;
    QString target_;
    QString sourceJid_;
    QHash<QString, Route> routes_;
    QHash<QString, QString> tokensById_;
    QQueue<QString> routeOrder_;
    QSet<QString> seen_;
    QQueue<QString> seenOrder_;
};
#endif
