/*
 * SPDX-FileCopyrightText: 2026 Sergei Ilinykh
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "qca-otr/crypto.h"

// Deterministic test-only exponents in the standard DSA domain. Do not
// generate or cache secret identities in static storage.
inline QcaOtr::DsaPrivateKey testDsaKey(int x)
{
    QCA::KeyGenerator generator;
    const auto group = generator.createDLGroup(QCA::DSA_1024, QcaOtr::dsaProvider());
    if (group.isNull())
        return {};
    return { { group.p(), group.q(), group.g() }, QCA::BigInteger(x) };
}
