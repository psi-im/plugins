/*
 * SPDX-FileCopyrightText: 2026 Sergei Ilinykh
 * SPDX-License-Identifier: MIT
 */

#include "qca-otr/crypto.h"

#include <QtCrypto/qcaprovider.h>

namespace QcaOtr {
namespace {

    QCA::BigInteger zero() { return QCA::BigInteger(0); }

    QCA::BigInteger one() { return QCA::BigInteger(1); }

    QCA::BigInteger two() { return QCA::BigInteger(2); }

    QCA::BigInteger positiveMod(const QCA::BigInteger &value, const QCA::BigInteger &modulus)
    {
        if (modulus <= zero())
            return zero();

        QCA::BigInteger result(value);
        result %= modulus;
        if (result < zero())
            result += modulus;
        return result;
    }

    QCA::BigInteger unsignedInteger(const QByteArray &bytes)
    {
        QByteArray positive;
        positive.reserve(bytes.size() + 1);
        positive.append('\0');
        positive.append(bytes);
        return QCA::BigInteger(QCA::SecureArray(positive));
    }

    QCA::BigInteger unsignedInteger(const QCA::SecureArray &bytes)
    {
        QCA::SecureArray positive(1, '\0');
        positive.append(bytes);
        return QCA::BigInteger(positive);
    }

    bool validDomain(const DsaDomain &domain)
    {
        return domain.p > two() && domain.q > one() && domain.g > one() && domain.g < domain.p;
    }

    constexpr int DsaScalarBytes = 20;
    constexpr QCA::SignatureAlgorithm RawDsa { QCA::SignatureScheme::DSA, QCA::SignatureDigest::None };

    bool signatureDomain(const DsaDomain &domain)
    {
        const auto p = domain.p.toArray();
        const auto q = domain.q.toArray();
        return validDomain(domain) && p.size() == 129 && p[0] == 0 && (static_cast<unsigned char>(p[1]) & 0x80)
            && q.size() == DsaScalarBytes + 1 && q[0] == 0 && (static_cast<unsigned char>(q[1]) & 0x80);
    }

    bool fixedScalar(const QCA::BigInteger &value, QCA::SecureArray *output)
    {
        if (value < zero())
            return false;
        const auto bytes = value.toArray();
        int offset = 0;
        while (offset < bytes.size() && bytes[offset] == 0)
            ++offset;
        const int length = bytes.size() - offset;
        if (length > DsaScalarBytes)
            return false;
        QCA::SecureArray result(DsaScalarBytes, 0);
        for (int i = 0; i < length; ++i)
            result[DsaScalarBytes - length + i] = bytes[offset + i];
        *output = result;
        return true;
    }

} // namespace

QString dsaProvider()
{
    for (const auto *provider : QCA::providers()) {
        const auto features = provider->features();
        if (features.contains(QStringLiteral("dsa-raw")) && features.contains(QStringLiteral("dsa"))
            && features.contains(QStringLiteral("pkey")))
            return provider->name();
    }
    return {};
}

DsaPublicKey dsaPublicKey(const DsaPrivateKey &privateKey)
{
    DsaPublicKey result;
    result.domain = privateKey.domain;
    if (validDomain(privateKey.domain) && privateKey.x > zero() && privateKey.x < privateKey.domain.q) {
        result.y = QCA::BigIntegerMath::modPow(privateKey.domain.g, privateKey.x, privateKey.domain.p);
    }
    return result;
}

bool dsaSignDigest(const DsaPrivateKey &privateKey, const QByteArray &digest, DsaSignature *signature)
{
    if (!signature || !signatureDomain(privateKey.domain) || privateKey.x <= zero()
        || privateKey.x >= privateKey.domain.q)
        return false;

    const auto provider = dsaProvider();
    if (provider.isEmpty())
        return false;

    // OTR reduces the entire HMAC to an integer modulo q. Passing the
    // unreduced HMAC to a normal DSA digest API would truncate it.
    QCA::SecureArray representative;
    if (!fixedScalar(positiveMod(unsignedInteger(digest), privateKey.domain.q), &representative))
        return false;

    const auto publicKey = dsaPublicKey(privateKey);
    QCA::DSAPrivateKey key(QCA::DLGroup(privateKey.domain.p, privateKey.domain.q, privateKey.domain.g),
                          publicKey.y, privateKey.x, provider);
    if (key.isNull())
        return false;

    const auto encoded = key.signMessage(representative, RawDsa, QCA::IEEE_1363);
    if (encoded.size() != 2 * DsaScalarBytes)
        return false;

    const auto r = unsignedInteger(encoded.left(DsaScalarBytes));
    const auto s = unsignedInteger(encoded.mid(DsaScalarBytes));
    if (r <= zero() || r >= privateKey.domain.q || s <= zero() || s >= privateKey.domain.q)
        return false;

    signature->r = r;
    signature->s = s;
    return true;
}

bool dsaVerifyDigest(const DsaPublicKey &publicKey, const QByteArray &digest, const DsaSignature &signature)
{
    if (!signatureDomain(publicKey.domain) || publicKey.y <= zero() || publicKey.y >= publicKey.domain.p
        || signature.r <= zero() || signature.r >= publicKey.domain.q || signature.s <= zero()
        || signature.s >= publicKey.domain.q)
        return false;

    const auto provider = dsaProvider();
    if (provider.isEmpty())
        return false;

    QCA::SecureArray representative, r, s;
    if (!fixedScalar(positiveMod(unsignedInteger(digest), publicKey.domain.q), &representative)
        || !fixedScalar(signature.r, &r) || !fixedScalar(signature.s, &s))
        return false;

    QCA::DSAPublicKey key(QCA::DLGroup(publicKey.domain.p, publicKey.domain.q, publicKey.domain.g),
                         publicKey.y, provider);
    if (key.isNull())
        return false;

    return key.verifyMessage(representative, r.toByteArray() + s.toByteArray(), RawDsa, QCA::IEEE_1363);
}

QByteArray sha1(const QByteArray &data)
{
    if (!QCA::isSupported("sha1"))
        return { };

    QCA::Hash hash(QStringLiteral("sha1"));
    return hash.hash(data).toByteArray();
}

QByteArray sha256(const QByteArray &data)
{
    if (!QCA::isSupported("sha256"))
        return { };

    QCA::Hash hash(QStringLiteral("sha256"));
    return hash.hash(data).toByteArray();
}

QCA::SecureArray sha1Secure(const QCA::SecureArray &data)
{
    if (!QCA::isSupported("sha1"))
        return { };

    QCA::Hash hash(QStringLiteral("sha1"));
    return QCA::SecureArray(hash.hash(data));
}

QCA::SecureArray sha256Secure(const QCA::SecureArray &data)
{
    if (!QCA::isSupported("sha256"))
        return { };

    QCA::Hash hash(QStringLiteral("sha256"));
    return QCA::SecureArray(hash.hash(data));
}

QByteArray hmacSha1(const QCA::SecureArray &key, const QByteArray &data)
{
    if (!QCA::isSupported("hmac(sha1)"))
        return { };

    QCA::MessageAuthenticationCode mac(QStringLiteral("hmac(sha1)"), QCA::SymmetricKey(key));
    mac.update(data);
    return mac.final().toByteArray();
}

QByteArray hmacSha256(const QCA::SecureArray &key, const QByteArray &data)
{
    if (!QCA::isSupported("hmac(sha256)"))
        return { };

    QCA::MessageAuthenticationCode mac(QStringLiteral("hmac(sha256)"), QCA::SymmetricKey(key));
    mac.update(data);
    return mac.final().toByteArray();
}

bool aes128Ctr(const QCA::SecureArray &key, const QByteArray &counter, const QByteArray &input, QByteArray *output)
{
    if (!output || key.size() != 16 || counter.size() != 16 || !QCA::isSupported("aes128-ctr"))
        return false;

    QCA::Cipher cipher(QStringLiteral("aes128"), QCA::Cipher::CTR, QCA::Cipher::NoPadding, QCA::Encode,
                       QCA::SymmetricKey(key), QCA::InitializationVector(counter));

    QByteArray result = cipher.update(input).toByteArray();
    if (!cipher.ok())
        return false;

    result += cipher.final().toByteArray();
    if (!cipher.ok())
        return false;

    *output = result;
    return true;
}

} // namespace QcaOtr
