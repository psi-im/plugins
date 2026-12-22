// SPDX-License-Identifier: GPL-3.0-only
// Ported from MatterLeast's seasonal snow plugin (Ri0n/matterleast).

#pragma once

#include <QAbstractButton>
#include <QEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QRegion>
#include <QTransform>
#include <QHBoxLayout>
#include <QSpacerItem>

namespace SeasonalSnow {

// A static, clickable decoration, not part of the animated snow surface.
// It is a sibling of the avatar so that the few pixels above the avatar
// and beside the avatar can be used without clipping the cap. A temporary
// layout spacer reserves the overhang next to the profile text.
class SnowHat final : public QAbstractButton
{
public:
    explicit SnowHat(QWidget& avatar)
        : QAbstractButton(avatar.parentWidget()), _avatar(&avatar)
    {
        setObjectName(QStringLiteral("seasonalSnowHat"));
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAutoFillBackground(false);
        hide();
        _layout = qobject_cast<QHBoxLayout*>(parentWidget()->layout());
        if (_layout && _layout->indexOf(&avatar) >= 0) {
            _spacer = new QSpacerItem(0, 0, QSizePolicy::Fixed, QSizePolicy::Minimum);
            _layout->insertSpacerItem(_layout->indexOf(&avatar) + 1, _spacer);
        }
        avatar.installEventFilter(this);
        parentWidget()->installEventFilter(this);
    }

    ~SnowHat() override
    {
        if (_avatar)
            _avatar->removeEventFilter(this);
        if (parentWidget())
            parentWidget()->removeEventFilter(this);
        if (_layout && _spacer) {
            _layout->removeItem(_spacer);
            delete _spacer;
            _layout->invalidate();
        }
    }

    void setSeasonState(bool available, bool running, const QString& actionText)
    {
        _available = available;
        _running = running;
        setToolTip(actionText);
        setAccessibleName(actionText);
        refreshPlacement();
        update();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == _avatar || watched == parentWidget()) {
            switch (event->type()) {
            case QEvent::Hide:
                hide();
                requestRightOverhang(0);
                break;
            case QEvent::Show:
            case QEvent::Move:
            case QEvent::Resize:
            case QEvent::EnabledChange:
            case QEvent::LayoutRequest:
            case QEvent::LayoutDirectionChange:
                refreshPlacement();
                break;
            default:
                break;
            }
        }
        return false;
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setWorldTransform(_artworkTransform);

        QLinearGradient red(20, 2, 29, 24);
        red.setColorAt(0, _running ? QColor(242, 70, 73) : QColor(184, 120, 122));
        red.setColorAt(1, _running ? QColor(184, 23, 44) : QColor(98, 60, 70));
        p.fillPath(cap(), red);

        QPainterPath highlight;
        highlight.moveTo(33, 3.7);
        highlight.cubicTo(41, 5, 47, 8, 52, 13);
        p.setPen(QPen(_running ? QColor(255, 121, 117, 115) : QColor(214, 162, 163, 85),
                      1.2, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(highlight);

        QLinearGradient fur(0, 13, 0, 28);
        fur.setColorAt(0, QColor(255, 255, 255));
        fur.setColorAt(1, QColor(220, 225, 229));
        p.fillPath(brim(), fur);

        QLinearGradient fluff(0, 16, 0, 28);
        fluff.setColorAt(0, QColor(255, 255, 255));
        fluff.setColorAt(1, QColor(220, 225, 229));
        p.fillPath(pom(), fluff);
    }

private:
    // Artwork coordinates are defined relative to a 48px circular avatar
    // at (6, 10), with the pom-pom entirely to its right.
    static constexpr qreal ArtworkWidth = 70.0;
    static constexpr qreal ArtworkHeight = 29.0;

    static QPainterPath cap()
    {
        QPainterPath path;
        path.moveTo(8.9, 20.5);
        path.cubicTo(10.5, 8.5, 17.8, 1.5, 28, 1.7);
        path.cubicTo(37, 1.3, 44.8, 4.7, 52.1, 10.8);
        path.cubicTo(56.3, 14.6, 58.4, 17.4, 62.8, 20.6);
        path.lineTo(59.4, 23.3);
        path.cubicTo(54.8, 20.8, 50.1, 15.3, 44.3, 12.4);
        path.cubicTo(48.8, 16.2, 51.8, 18.7, 53.2, 23);
        path.cubicTo(40.7, 19.1, 20.4, 14.5, 8.9, 20.5);
        path.closeSubpath();
        return path;
    }

    static QPainterPath brim()
    {
        // Both ends wrap the circular avatar; the lower edge completely
        // covers the bottom of the red fabric (except for the bent tip).
        QPainterPath path;
        path.moveTo(9.5, 16.8);
        path.cubicTo(19, 12.8, 32, 13.1, 43, 16);
        path.cubicTo(48, 17.5, 52.8, 19.4, 54.5, 21.2);
        path.cubicTo(56.5, 23, 55, 27, 52.4, 26.7);
        path.cubicTo(42, 22.7, 17, 18.2, 9.2, 25.2);
        path.cubicTo(6.6, 26.4, 5.6, 23.3, 6.5, 20.8);
        path.cubicTo(7, 18.7, 8.1, 17.4, 9.5, 16.8);
        path.closeSubpath();
        return path;
    }

    static QPainterPath pom()
    {
        QPainterPath path;
        path.moveTo(62, 16.3);
        path.cubicTo(64, 15.6, 66, 17, 66.8, 18.5);
        path.cubicTo(69, 19.5, 69.2, 22, 68, 23.3);
        path.cubicTo(68.2, 26, 65.7, 27.3, 63.9, 26.7);
        path.cubicTo(62.4, 28.2, 59.5, 26.5, 59.2, 24.9);
        path.cubicTo(57, 23.8, 56.8, 21.5, 58.4, 19.8);
        path.cubicTo(58.8, 17.8, 60.5, 16.2, 62, 16.3);
        path.closeSubpath();
        return path;
    }

    void requestRightOverhang(int pixels)
    {
        if (!_layout || !_spacer || _overhang == pixels)
            return;
        _overhang = pixels;
        _spacer->changeSize(pixels, 0, QSizePolicy::Fixed, QSizePolicy::Minimum);
        _layout->invalidate();
    }

    void refreshPlacement()
    {
        if (!_available || !_avatar || !_avatar->isVisible() || !_avatar->isEnabled()
            || _avatar->parentWidget() != parentWidget()) {
            hide();
            requestRightOverhang(0);
            return;
        }
        const auto avatar = _avatar->geometry();
        const qreal sx = avatar.width() / 48.0;
        const qreal sy = avatar.height() / 48.0;
        const bool rtl = parentWidget()->layoutDirection() == Qt::RightToLeft;
        const int artworkWidth = qRound(ArtworkWidth * sx);
        const int artworkHeight = qRound(ArtworkHeight * sy);
        const int left = rtl ? avatar.right() + 1 + qRound(6 * sx) - artworkWidth
                             : avatar.left() - qRound(6 * sx);
        // Psi's roster header can have a zero top margin. Lower the hat just
        // enough to keep the crown visible instead of resizing the avatar.
        const QRect bounds(left, qMax(0, avatar.top() - qRound(10 * sy)),
                           artworkWidth, artworkHeight);
        const auto placement = bounds.intersected(parentWidget()->rect());
        if (placement.width() < 12 || placement.height() < 8) {
            hide();
            requestRightOverhang(0);
            return;
        }

        // Clip at the header boundary rather than squeeze the artwork:
        // the brim must stay aligned with the avatar's circle.
        QTransform transform;
        transform.translate(bounds.left() - placement.left(), bounds.top() - placement.top());
        if (rtl) {
            transform.translate(bounds.width(), 0);
            transform.scale(-1, 1);
        }
        transform.scale(bounds.width() / ArtworkWidth, bounds.height() / ArtworkHeight);
        if (geometry() != placement || _artworkTransform != transform || mask().isEmpty()) {
            _artworkTransform = transform;
            setGeometry(placement);
            const auto shape = transform.map(cap().united(brim()).united(pom()));
            QPainterPathStroker fringe;
            fringe.setWidth(2.0);
            const auto hit = shape.united(fringe.createStroke(shape));
            setMask(QRegion(hit.toFillPolygon().toPolygon()).intersected(QRegion(rect())));
        }
        requestRightOverhang(qMax(0, rtl ? avatar.left() - bounds.left()
                                         : bounds.right() - avatar.right()));
        show();
        raise();
    }

    QPointer<QHBoxLayout> _layout;
    QSpacerItem* _spacer = nullptr; // owned by the layout while inserted
    int _overhang = 0;
    QTransform _artworkTransform;
    QPointer<QWidget> _avatar;
    bool _available = false;
    bool _running = true;
};

} // namespace SeasonalSnow
