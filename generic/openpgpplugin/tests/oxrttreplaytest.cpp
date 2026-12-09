// SPDX-License-Identifier: GPL-2.0-or-later
#include "oxrttreplaycache.h"

int main()
{
    OxRttReplayCache cache;
    QByteArray digest(32, 'a');
    if (!cache.accept(digest, 0) || cache.accept(digest, 120000)
        || cache.accept(digest, OxRttReplayCache::LifetimeMs - 1)
        || !cache.accept(digest, OxRttReplayCache::LifetimeMs))
        return 1;
    if (cache.accept({}, OxRttReplayCache::LifetimeMs))
        return 2;
    OxRttReplayCache full;
    for (int i = 0; i < OxRttReplayCache::Capacity; ++i) {
        QByteArray key(32, 'x');
        key[0] = char(i & 255);
        key[1] = char(i >> 8);
        if (!full.accept(key, 0))
            return 3;
    }
    if (full.accept(digest, 1) || !full.accept(digest, OxRttReplayCache::LifetimeMs))
        return 4;
    return 0;
}
