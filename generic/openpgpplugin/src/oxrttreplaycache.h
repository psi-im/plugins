// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QQueue>

// Shared by all sessions of the OX provider. Only authenticated live RTT
// reaches this cache. Retain digests for the whole +/-120 s acceptance
// window, even when a packet was first received with a future timestamp.
class OxRttReplayCache {
public:
    bool accept(const QByteArray &digest)
    {
        if (!clock_.isValid())
            clock_.start();
        return accept(digest, clock_.elapsed());
    }

    bool accept(const QByteArray &digest, qint64 now)
    {
        while (!order_.isEmpty() && order_.head().second <= now) {
            seen_.remove(order_.head().first);
            order_.dequeue();
        }
        // Do not evict unexpired entries to accept more traffic: that would
        // permit replays. Fail closed on saturation instead.
        if (digest.size() != 32 || seen_.contains(digest) || seen_.size() >= Capacity)
            return false;
        seen_.insert(digest, true);
        order_.enqueue(qMakePair(digest, now + LifetimeMs));
        return true;
    }

    static constexpr int Capacity = 8192;
    static constexpr qint64 LifetimeMs = 241000;

private:
    QElapsedTimer clock_;
    QHash<QByteArray, bool> seen_;
    QQueue<QPair<QByteArray, qint64>> order_;
};
