// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "encryptionmethodprovider.h"
#include <QObject>
#include <memory>

class OxRttReplayCache;

class AccountInfoAccessingHost;
class ContactInfoAccessingHost;
class OptionAccessingHost;
class PsiAccountControllingHost;

class OpenPgpEncryptionProvider final : public QObject, public EncryptionMethodProvider {
    Q_OBJECT
public:
    explicit OpenPgpEncryptionProvider(AccountInfoAccessingHost *accountInfo, ContactInfoAccessingHost *contacts, bool ox = false);

    void setSettingsHosts(OptionAccessingHost *options, PsiAccountControllingHost *accounts);
    UiCapabilities uiCapabilities() const override;
    QWidget *createSettingsWidget(int account, QWidget *parent) override;

    QString id() const override;
    QString name() const override;
    QIcon icon() const override;
    Capabilities capabilities() const override;
    QStringList features() const override;
    bool canDecrypt(int account, const QDomElement &stanza) const override;
    Availability availability(int account, const QString &fullJid) const override;
    bool fullContentAvailable(int account, const QString &fullJid) const override;
    QString stanzaFingerprint(int account, const QDomElement &stanza) const override;
    Session *startSession(int account, const Context &context) override;

private:
    AccountInfoAccessingHost *accountInfo_;
    ContactInfoAccessingHost *contacts_;
    OptionAccessingHost *optionHost_ = nullptr;
    PsiAccountControllingHost *accountHost_ = nullptr;
    bool ox_;
    bool gpgAvailable_ = false;
    std::shared_ptr<OxRttReplayCache> replayCache_;
};
