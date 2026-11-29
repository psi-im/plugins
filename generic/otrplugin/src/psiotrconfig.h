/*
 * psiotrconfig.h - Configuration dialogs
 *
 * Off-the-Record Messaging plugin for Psi
 * Copyright (C) 2007-2011  Timo Engel (timo-e@freenet.de)
 *                    2011  Florian Fieber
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

#ifndef PSIOTRCONFIG_H_
#define PSIOTRCONFIG_H_

#include "otrmessaging.h"

#include <QVariant>
#include <QWidget>

class OptionAccessingHost;
class QButtonGroup;
class QCheckBox;
class QStandardItemModel;
class QTableView;
class QPoint;

// ---------------------------------------------------------------------------

namespace psiotr {

// ---------------------------------------------------------------------------

const QString  OPTION_POLICY            = "otr-policy";
const QVariant DEFAULT_POLICY           = QVariant(OTR_POLICY_ENABLED);
const QString  OPTION_END_WHEN_OFFLINE  = "end-session-when-offline";
const QVariant DEFAULT_END_WHEN_OFFLINE = QVariant(true);

// ---------------------------------------------------------------------------

/**
 * OTR settings for the account selected on the Security page.
 */
class ConfigDialog : public QWidget {
    Q_OBJECT

public:
    ConfigDialog(OtrMessaging *otr, OptionAccessingHost *optionHost, const QString &accountId,
                 QWidget *parent = nullptr);
};

// ---------------------------------------------------------------------------

/**
 * Configure OTR policy.
 */
class ConfigOtrWidget : public QWidget {
    Q_OBJECT

public:
    ConfigOtrWidget(OptionAccessingHost *optionHost, QWidget *parent = nullptr);

private:
    OptionAccessingHost *m_optionHost;

    QButtonGroup *m_policy;

    QCheckBox *m_endWhenOffline;

private slots:
    void updateOptions();
};

// ---------------------------------------------------------------------------

/**
 * Show fingerprint of your contacts.
 */
class FingerprintWidget : public QWidget {
    Q_OBJECT

public:
    FingerprintWidget(OtrMessaging *otr, const QString &accountId, QWidget *parent = nullptr);

protected:
    void updateData();

private:
    OtrMessaging       *m_otr;
    QTableView         *m_table;
    QStandardItemModel *m_tableModel;
    QList<Fingerprint>  m_fingerprints;
    QString             m_accountId;

private slots:
    void deleteKnownKey();
    void verifyKnownKey();
    void revokeKnownKey();
    void copyFingerprint();
    void contextMenu(const QPoint &pos);
};

// ---------------------------------------------------------------------------

/**
 * Display a table with account and fingerprint of private key.
 */
class PrivKeyWidget : public QWidget {
    Q_OBJECT

public:
    PrivKeyWidget(OtrMessaging *otr, const QString &accountId, QWidget *parent);

protected:
    void updateData();

private:
    OtrMessaging       *m_otr;
    QTableView         *m_table;
    QStandardItemModel *m_tableModel;
    QString             m_accountId;
    QString             m_fingerprint;

private slots:
    void deleteOwnKey();
    void generateNewKey();
    void copyFingerprint();
    void contextMenu(const QPoint &pos);
};

//-----------------------------------------------------------------------------

} // namespace psiotr

#endif
