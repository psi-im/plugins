// SPDX-License-Identifier: GPL-3.0-only
// Ported from MatterLeast's seasonal snow plugin (Ri0n/matterleast).

#pragma once

#include <QtGlobal>

namespace SeasonalSnow {

constexpr int MinimumSizePercent = 50;
constexpr int MaximumSizePercent = 300;
constexpr int DefaultSizePercent = 150;
constexpr int MinimumIntensityPercent = 25;
constexpr int MaximumIntensityPercent = 250;
constexpr int DefaultIntensityPercent = 100;
constexpr int MinimumFramesPerSecond = 15;
constexpr int MaximumFramesPerSecond = 30;
constexpr int DefaultFramesPerSecond = 15;

inline int flakeCountForArea(int width, int height, int intensityPercent)
{
    if (width <= 0 || height <= 0) {
        return 0;
    }
    const int base = qBound(6, width * height / 52000, 22);
    const int intensity = qBound(MinimumIntensityPercent, intensityPercent, MaximumIntensityPercent);
    return qBound(1, qRound(base * intensity / 100.0), 55);
}

inline double radiusScale(int sizePercent)
{
    return qBound(MinimumSizePercent, sizePercent, MaximumSizePercent) / 100.0;
}

} // namespace SeasonalSnow
