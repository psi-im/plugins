// SPDX-License-Identifier: GPL-3.0-only
// Ported from MatterLeast's seasonal snow plugin (Ri0n/matterleast).

#pragma once

#include <array>
#include <cmath>

#include <QColor>
#include <QPainter>
#include <QPixmap>
#include <QRectF>
#include <QtGlobal>
#include <QtMath>

#include "SnowSettings.h"

namespace SeasonalSnow {

// Six identical arms repeat after 60 degrees. One-degree steps are smaller
// than a physical pixel at the normal radius and screen scale.
constexpr int SpriteSizeCount = 3;
constexpr int SpriteAngleCount = 60;

inline double baseRadius(int sizeIndex)
{
    constexpr std::array<double, SpriteSizeCount> radii {{3.0, 4.75, 6.5}};
    return radii[sizeIndex];
}

inline int spriteAngle(double angle)
{
    const auto wrapped = std::fmod(angle, 60.0);
    return (qRound(wrapped) + SpriteAngleCount) % SpriteAngleCount;
}

// GUI-thread, overlay-local cache. Only frames actually shown are generated.
// One configuration at a time: changing scale, DPR or frost color discards
// the previous set instead of retaining an unbounded collection of pixmaps.
class SnowSprites final
{
public:
    bool configure(int sizePercent, qreal dpr, const QColor& frost)
    {
        dpr = qMax(qreal(1), dpr);
        if (_sizePercent == sizePercent && _dpr == dpr && _frost == frost)
            return false;

        clear();
        _sizePercent = sizePercent;
        _dpr = dpr;
        _frost = frost;
        for (int size = 0; size < SpriteSizeCount; ++size) {
            // Allow for round caps in logical pixels, then leave two physical
            // pixels for raster antialiasing and a transparent border.
            _halfExtent[size] = qCeil((baseRadius(size) * radiusScale(sizePercent) + 0.5) * dpr) + 2;
        }
        return true;
    }

    void clear()
    {
        for (auto& frames : _frames)
            for (auto& frame : frames)
                frame = QPixmap();
        _sizePercent = 0;
    }

    QRectF rect(int size, const QPointF& center) const
    {
        const int half = _halfExtent[size];
        // Align the destination to physical pixels: no scaling or fractional
        // texture filtering in the animation paint path.
        return QRectF((qRound(center.x() * _dpr) - half) / _dpr,
                     (qRound(center.y() * _dpr) - half) / _dpr,
                     2 * half / _dpr, 2 * half / _dpr);
    }

    const QPixmap& frame(int size, int angle)
    {
        auto& pixmap = _frames[size][angle];
        if (!pixmap.isNull())
            return pixmap;

        const int half = _halfExtent[size];
        pixmap = QPixmap(2 * half, 2 * half);
        pixmap.fill(Qt::transparent);
        {
            QPainter painter(&pixmap);
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setPen(QPen(_frost, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.translate(half, half);
            painter.scale(_dpr, _dpr);
            painter.rotate(angle);
            const double radius = baseRadius(size) * radiusScale(_sizePercent);
            const double branchY = -radius * 0.65;
            const double branch = radius * 0.25;
            for (int arm = 0; arm < 6; ++arm) {
                painter.drawLine(QPointF(0, 0), QPointF(0, -radius));
                painter.drawLine(QPointF(0, branchY), QPointF(-branch, branchY - branch));
                painter.drawLine(QPointF(0, branchY), QPointF(branch, branchY - branch));
                painter.rotate(60);
            }
        }
        pixmap.setDevicePixelRatio(_dpr);
        return pixmap;
    }

private:
    std::array<std::array<QPixmap, SpriteAngleCount>, SpriteSizeCount> _frames;
    std::array<int, SpriteSizeCount> _halfExtent {};
    int _sizePercent = 0;
    qreal _dpr = 1.0;
    QColor _frost;
};

} // namespace SeasonalSnow
