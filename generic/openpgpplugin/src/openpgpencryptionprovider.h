// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "encryptionmethodprovider.h"

class AccountInfoAccessingHost;

class OpenPgpEncryptionProvider final : public EncryptionMethodProvider {
public:
    explicit OpenPgpEncryptionProvider(AccountInfoAccessingHost *accountInfo);

    QString id() const override;
    QString name() const override;
    QIcon icon() const override;
    Capabilities capabilities() const override;
    QStringList features() const override;
    bool canDecrypt(int account, const QDomElement &stanza) const override;
    Availability availability(int account, const QString &fullJid) const override;
    Session *startSession(int account, const Context &context) override;

private:
    AccountInfoAccessingHost *accountInfo_;
    bool gpgAvailable_ = false;
};
