// SPDX-License-Identifier: GPL-3.0-only
// Ported from MatterLeast's seasonal snow plugin (Ri0n/matterleast).

#include <algorithm>
#include <cmath>

#include <QBackingStore>
#include <QDate>
#include <QDateTime>
#include <QElapsedTimer>
#include <QEvent>
#include <QGuiApplication>
#include <QPainter>
#include <QPaintEvent>
#include <QRegion>
#include <QPalette>
#include <QPointer>
#include <QHash>
#include <QLoggingCategory>
#include <QRandomGenerator>
#include <QSurfaceFormat>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <QWindow>
#include <QApplication>
#include <QFormLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QActionGroup>
#include <QSpinBox>
#include "psiplugin.h"
#include "optionaccessor.h"
#include "optionaccessinghost.h"

#include "SnowHat.h"
#include "SnowSeason.h"
#include "SnowSettings.h"
#include "SnowSprites.h"

namespace {

Q_LOGGING_CATEGORY(snowLog, "psi.seasonal.snow", QtWarningMsg)
Q_LOGGING_CATEGORY(snowPerfLog, "psi.seasonal.snow.perf", QtWarningMsg)
constexpr double Pi = 3.14159265358979323846;
using namespace SeasonalSnow;

bool seasonAvailable()
{
    return activeOn(QDate::currentDate())
        || qEnvironmentVariable("PSI_SNOW_PREVIEW") == QLatin1String("1");
}

double randomBetween(double lower, double upper)
{
    return lower + (upper - lower) * QRandomGenerator::global()->generateDouble();
}

struct Snowflake {
    double baseX = 0;
    double y = 0;
    int sizeIndex = 0;
    double x = 0;
    double speed = 0;
    double angle = 0;
    double spin = 0;
    double sway = 0;
    double phase = 0;
    double phaseSpeed = 0;
};

class SnowOverlay final : public QWidget
{
    // A Wayland subsurface with its own backing store keeps snow damage away
    // from the QWidget hierarchy. The widget remains the fallback renderer.
    class Surface final : public QWindow
    {
    public:
        Surface(QWindow* parent, SnowOverlay& overlay)
            : QWindow(parent), _overlay(overlay), _store(this)
        {
            setObjectName(QStringLiteral("seasonalSnowSurface"));
            setFlags(Qt::FramelessWindowHint | Qt::WindowTransparentForInput
                     | Qt::WindowDoesNotAcceptFocus);
            auto alphaFormat = format();
            alphaFormat.setAlphaBufferSize(8);
            setFormat(alphaFormat);
        }

        void render(QRegion dirty)
        {
            if (!isExposed() || size().isEmpty())
                return;
            const bool sizeChanged = _store.size() != size();
            if (sizeChanged)
                _store.resize(size());
            if (_overlay.syncSprites() || sizeChanged)
                dirty = QRect(QPoint(), size());

            _store.beginPaint(dirty);
            {
                QPainter painter(_store.paintDevice());
                // Clear old sprites in this surface's alpha buffer.
                painter.setCompositionMode(QPainter::CompositionMode_Source);
                for (const auto& part : dirty)
                    painter.fillRect(part, Qt::transparent);
                painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
                painter.setClipRegion(dirty);
                _overlay.paintSprites(painter, dirty);
            }
            _store.endPaint();
            _store.flush(dirty);
        }

    protected:
        void exposeEvent(QExposeEvent*) override
        {
            render(QRect(QPoint(), size()));
        }

    private:
        SnowOverlay& _overlay;
        QBackingStore _store;
    };

public:
    explicit SnowOverlay(QWidget* host, int sizePercent, int intensityPercent,
                         int framesPerSecond, bool snowActive)
        // Psi can turn sibling widgets into native windows (e.g. when the
        // roster viewport requests a winId()). Preserve click-through at
        // the window-system level as well as in QWidget hit testing.
        : QWidget(host, Qt::WindowTransparentForInput)
        , _host(host)
        , _frameTimer(this)
        , _sizePercent(sizePercent)
        , _intensityPercent(intensityPercent)
        , _snowActive(snowActive)
    {
        setObjectName(QStringLiteral("seasonalSnowOverlay"));
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        // The fallback shares the main window's backing store. Qt must
        // repaint the background under the old positions before drawing snow.
        setAutoFillBackground(false);
        setFocusPolicy(Qt::NoFocus);
        hide();
        setGeometry(host->rect());
        setProperty("snowflakeSizePercent", _sizePercent);

        _frameTimer.setTimerType(Qt::PreciseTimer);
        setFrameRate(framesPerSecond);
        connect(&_frameTimer, &QTimer::timeout, this, &SnowOverlay::advance);

        _frameTimer.setObjectName(QStringLiteral("seasonalSnowFrameTimer"));
        host->installEventFilter(this);
        refreshVisibility();
    }

    ~SnowOverlay() override
    {
        _frameTimer.stop();
        if (_host) {
            _host->removeEventFilter(this);
        }
        delete _surface.data();
    }

    void setSnowActive(bool active)
    {
        if (_snowActive == active)
            return;
        _snowActive = active;
        refreshVisibility();
        if (!active)
            _sprites.clear();
    }

    void applySettings(int sizePercent, int intensityPercent, int framesPerSecond)
    {
        setFrameRate(framesPerSecond);
        if (_sizePercent == sizePercent && _intensityPercent == intensityPercent)
            return;
        _sizePercent = sizePercent;
        _intensityPercent = intensityPercent;
        setProperty("snowflakeSizePercent", _sizePercent);
        adjustPopulation();
        if (_snowActive) repaintSnow(rect());
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched != _host || !event) {
            return QWidget::eventFilter(watched, event);
        }

        switch (event->type()) {
        case QEvent::Resize:
            setGeometry(_host->rect());
            adjustPopulation();
            if (_surface)
                _surface->resize(size());
            else
                raise();
            break;
        case QEvent::Show:
        case QEvent::WindowStateChange:
        case QEvent::WinIdChange:
            // Inspect visibility and the native parent after Qt's transition.
            QTimer::singleShot(0, this, [this] { refreshVisibility(); });
            break;
        case QEvent::ChildAdded:
        case QEvent::LayoutRequest:
            // MainWin may rebuild its toolbars or central widget at runtime.
            QTimer::singleShot(0, this, [this] { if (isVisible()) raise(); });
            break;
        case QEvent::Hide:
            stopAnimation();
            delete _surface.data();
            break;
        default:
            break;
        }
        return false;
    }

    void showEvent(QShowEvent* event) override
    {
        QWidget::showEvent(event);
        adjustPopulation();
        refreshVisibility();
    }

    void hideEvent(QHideEvent* event) override
    {
        QWidget::hideEvent(event);
        stopAnimation();
    }

    void changeEvent(QEvent* event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::PaletteChange && _surface)
            _surface->render(rect());
    }

    void paintEvent(QPaintEvent* event) override
    {
        // A palette/DPR change can arrive on a partial paint; refresh the
        // remaining old sprite bounds once, not on every animation frame.
        if (syncSprites())
            update();

        QPainter painter(this);
        paintSprites(painter, event->region());
    }

private:
    void repaintSnow(const QRegion& dirty)
    {
        if (_surface)
            _surface->render(dirty);
        else
            update(dirty);
    }

    void paintSprites(QPainter& painter, const QRegion& dirty)
    {
        for (const Snowflake& flake : _flakes) {
            const auto target = spriteRect(flake);
            if (!dirty.intersects(target.toAlignedRect()))
                continue;
            painter.drawPixmap(target.topLeft(),
                               _sprites.frame(flake.sizeIndex, spriteAngle(flake.angle)));
        }
    }

    qreal spriteDpr() const
    {
        return _surface ? _surface->devicePixelRatio() : devicePixelRatioF();
    }

    bool syncSprites()
    {
        const bool dark = palette().color(QPalette::Window).lightness() < 130;
        const QColor frost = dark ? QColor(235, 245, 255, 90)
                                  : QColor(75, 100, 130, 66);
        return _sprites.configure(_sizePercent, spriteDpr(), frost);
    }

    QRectF spriteRect(const Snowflake& flake) const
    {
        return _sprites.rect(flake.sizeIndex, QPointF(flake.x, flake.y));
    }

    Snowflake createFlake(bool aboveViewport) const
    {
        Snowflake flake;
        flake.baseX = randomBetween(0, std::max(1, width()));
        flake.sizeIndex = QRandomGenerator::global()->bounded(SpriteSizeCount);
        flake.y = aboveViewport
            ? randomBetween(-80.0, -baseRadius(flake.sizeIndex) * radiusScale(_sizePercent))
            : randomBetween(0, std::max(1, height()));
        flake.speed = randomBetween(18.0, 34.0); // pixels per second
        flake.angle = randomBetween(0.0, 60.0);
        flake.spin = randomBetween(8.0, 22.0)
            * (randomBetween(0, 1) < 0.5 ? -1.0 : 1.0); // degrees/s
        flake.sway = randomBetween(3.0, 11.0);
        flake.phase = randomBetween(0, 2.0 * Pi);
        flake.phaseSpeed = randomBetween(0.35, 0.9);
        flake.x = flake.baseX + flake.sway * std::sin(flake.phase);
        return flake;
    }

    void adjustPopulation()
    {
        if (width() <= 0 || height() <= 0) {
            return;
        }
        if (!_snowActive) return;
        const int desired = SeasonalSnow::flakeCountForArea(
            width(), height(), _intensityPercent);
        while (static_cast<int>(_flakes.size()) < desired) {
            _flakes.push_back(createFlake(false));
        }
        if (static_cast<int>(_flakes.size()) > desired) {
            _flakes.resize(desired);
        }
        setProperty("snowflakeCount", desired);
    }

    void setFrameRate(int framesPerSecond)
    {
        const int interval = qRound(1000.0 / framesPerSecond);
        if (_frameTimer.interval() == interval)
            return;
        _frameTimer.setInterval(interval);
        resetFrameStatistics();
    }

    void resetFrameStatistics()
    {
        _perfClock.invalidate();
        _perfFrames = 0;
        _perfDirtyPixels = 0;
    }

    void stopAnimation()
    {
        _frameTimer.stop();
        _clock.invalidate();
        resetFrameStatistics();
    }

    void advance()
    {
        const qint64 elapsed = _clock.isValid() ? _clock.restart() : 0;
        if (!_clock.isValid()) {
            _clock.start();
        }
        const double seconds = std::min(0.1, elapsed / 1000.0);
        const bool spritesChanged = syncSprites();
        QRegion dirty;
        for (Snowflake& flake : _flakes) {
            const auto previous = spriteRect(flake);
            const int previousAngle = spriteAngle(flake.angle);
            const int previousSize = flake.sizeIndex;
            flake.y += flake.speed * seconds;
            flake.angle += flake.spin * seconds;
            if (flake.angle >= 60.0)
                flake.angle -= 60.0;
            else if (flake.angle < 0.0)
                flake.angle += 60.0;
            flake.phase += flake.phaseSpeed * seconds;
            flake.x = flake.baseX + flake.sway * std::sin(flake.phase);
            if (flake.y > height() + baseRadius(flake.sizeIndex)
                * radiusScale(_sizePercent) * 2) {
                flake = createFlake(true);
            }

            const auto next = spriteRect(flake);
            if (previous == next && previousSize == flake.sizeIndex
                && previousAngle == spriteAngle(flake.angle))
                continue;
            // Restore the old position even when a flake disappears or wraps.
            dirty |= previous.toAlignedRect().intersected(rect());
            dirty |= next.toAlignedRect().intersected(rect());
        }
        if (spritesChanged)
            repaintSnow(rect());
        else if (!dirty.isEmpty())
            repaintSnow(dirty);

        if (snowPerfLog().isDebugEnabled()) {
            if (!_perfClock.isValid())
                _perfClock.start();
            ++_perfFrames;
            if (spritesChanged)
                _perfDirtyPixels += qint64(width()) * height();
            else
                for (const auto& part : dirty)
                    _perfDirtyPixels += qint64(part.width()) * part.height();
            const auto ms = _perfClock.elapsed();
            if (ms >= 5000) {
                const auto full = qint64(width()) * height();
                qCDebug(snowPerfLog) << "fps:" << 1000.0 * _perfFrames / ms
                    << "flakes:" << _flakes.size()
                    << "mean dirty %:" << (full ? 100.0 * _perfDirtyPixels / (_perfFrames * full) : 0.0)
                    << "dpr:" << spriteDpr();
                _perfClock.restart();
                _perfFrames = 0;
                _perfDirtyPixels = 0;
            }
        }
    }

    void refreshVisibility()
    {
        const bool visible = _snowActive && _host && _host->isVisible()
            && !_host->isMinimized();
        if (!visible) {
            stopAnimation();
            delete _surface.data();
            if (isVisible())
                hide();
            return;
        }
        setGeometry(_host->rect());
        adjustPopulation();

        // Older Qt Wayland backends may ignore WindowTransparentForInput.
        const bool useSubsurface = QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
            && QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
        QWindow* parent = useSubsurface ? _host->windowHandle() : nullptr;
        if (_surface && _surface->parent() != parent)
            delete _surface.data();
        if (parent) {
            if (isVisible())
                hide();
            if (!_surface) {
                _surface = new Surface(parent, *this);
                _surface->setGeometry(rect());
                _surface->show();
            }
        } else {
            if (!isVisible())
                show();
            raise();
        }

        if (!_frameTimer.isActive()) {
            _clock.start();
            _frameTimer.start();
            qCDebug(snowLog) << "Frame timer running";
        }
    }

    QPointer<QWidget> _host;
    QPointer<Surface> _surface;
    QTimer _frameTimer;
    QElapsedTimer _clock;
    QVector<Snowflake> _flakes;
    SnowSprites _sprites;
    int _sizePercent = SeasonalSnow::DefaultSizePercent;
    int _intensityPercent = SeasonalSnow::DefaultIntensityPercent;
    bool _snowActive = false;
    QElapsedTimer _perfClock;
    qint64 _perfFrames = 0;
    qint64 _perfDirtyPixels = 0;
};

} // namespace

class SeasonalSnowPlugin final : public QObject, public PsiPlugin, public OptionAccessor
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.psi-im.SeasonalSnow" FILE "psiplugin.json")
    Q_INTERFACES(PsiPlugin OptionAccessor)

public:
    SeasonalSnowPlugin() : _calendarTimer(this)
    {
        _calendarTimer.setObjectName(QStringLiteral("seasonalSnowCalendarTimer"));
        _calendarTimer.setSingleShot(true);
        connect(&_calendarTimer, &QTimer::timeout, this, &SeasonalSnowPlugin::refreshSeason);
    }

    ~SeasonalSnowPlugin() override { disable(); }

    QString name() const override { return QStringLiteral("Seasonal Snow"); }

    void setOptionAccessingHost(OptionAccessingHost* host) override { _optionsHost = host; }
    void optionChanged(const QString&) override {}

    QWidget* options() override
    {
        if (!_enabled) loadSettings();
        auto* widget = new QWidget;
        auto* form = new QFormLayout(widget);
        _sizeEdit = new QSpinBox(widget);
        _sizeEdit->setObjectName(QStringLiteral("snowSize"));
        _sizeEdit->setRange(MinimumSizePercent, MaximumSizePercent);
        _sizeEdit->setSingleStep(10);
        _sizeEdit->setSuffix(QStringLiteral("%"));
        form->addRow(tr("Snowflake size"), _sizeEdit.data());
        _intensityEdit = new QSpinBox(widget);
        _intensityEdit->setObjectName(QStringLiteral("snowIntensity"));
        _intensityEdit->setRange(MinimumIntensityPercent, MaximumIntensityPercent);
        _intensityEdit->setSingleStep(25);
        _intensityEdit->setSuffix(QStringLiteral("%"));
        form->addRow(tr("Snow intensity"), _intensityEdit.data());
        _fpsEdit = new QSpinBox(widget);
        _fpsEdit->setObjectName(QStringLiteral("snowFps"));
        _fpsEdit->setRange(MinimumFramesPerSecond, MaximumFramesPerSecond);
        _fpsEdit->setSingleStep(5);
        _fpsEdit->setSuffix(QStringLiteral(" FPS"));
        form->addRow(tr("Frame rate"), _fpsEdit.data());
        restoreOptions();
        return widget;
    }

    void applyOptions() override
    {
        if (!_sizeEdit || !_intensityEdit || !_fpsEdit)
            return;
        _sizePercent = _sizeEdit->value();
        _intensityPercent = _intensityEdit->value();
        _framesPerSecond = _fpsEdit->value();
        saveSettings();
        applySettings();
    }

    void restoreOptions() override
    {
        // The options widget is owned by the host and may have been closed.
        if (_sizeEdit) _sizeEdit->setValue(_sizePercent);
        if (_intensityEdit) _intensityEdit->setValue(_intensityPercent);
        if (_fpsEdit) _fpsEdit->setValue(_framesPerSecond);
    }

    bool enable() override
    {
        if (_enabled)
            return true;
        loadSettings();
        _enabled = true;
        _snowEnabled = true;
        refreshSeason();
        return true;
    }

    bool disable() override
    {
        _enabled = false;
        _calendarTimer.stop();
        if (qApp)
            qApp->removeEventFilter(this);
        _seasonAvailable = false;
        clearWidgets();
        return true;
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        // Psi already names the roster window and its profile frame. Match
        // only these two widgets, never search arbitrary labels or dialogs.
        if (_enabled && _seasonAvailable && event->type() == QEvent::Show) {
            if (auto* widget = qobject_cast<QWidget*>(watched)) {
                if (isRosterWindow(widget) || widget->objectName() == QLatin1String("RosterAvatarFrame")) {
                    QPointer<QWidget> window(widget->window());
                    QTimer::singleShot(0, this, [this, window] {
                        if (window && _enabled && _seasonAvailable && isRosterWindow(window))
                            attachWindow(window);
                    });
                }
            }
        }
        return false;
    }

private:
    static bool isRosterWindow(QWidget* widget)
    {
        return widget && widget->isWindow() && qobject_cast<QMainWindow*>(widget)
            && widget->objectName() == QLatin1String("MainWin");
    }

    void attachWindow(QWidget* window)
    {
        if (!_overlays.value(window)) {
            auto* overlay = new SnowOverlay(window, _sizePercent, _intensityPercent,
                                            _framesPerSecond, _snowEnabled);
            _overlays.insert(window, overlay);
            connect(overlay, &QObject::destroyed, this, [this, window] { _overlays.remove(window); });
        }

        auto* frame = window->findChild<QWidget*>(QStringLiteral("RosterAvatarFrame"));
        if (!frame)
            return;
        auto* avatar = frame->findChild<QLabel*>(QStringLiteral("lb_avatar"), Qt::FindDirectChildrenOnly);
        if (!avatar || _hats.value(avatar))
            return;

        auto* hat = new SnowHat(*avatar);
        _hats.insert(avatar, hat);
        connect(avatar, &QObject::destroyed, hat, [hat] { delete hat; });
        connect(hat, &QObject::destroyed, this, [this, avatar] { _hats.remove(avatar); });
        connect(hat, &QAbstractButton::clicked, this, &SeasonalSnowPlugin::toggleSnow);
        hat->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(hat, &QWidget::customContextMenuRequested, this, [this, hat](const QPoint& pos) {
            showSnowMenu(hat, pos);
        });
        hat->setSeasonState(true, _snowEnabled, snowActionText());
    }

    void clearWidgets()
    {
        // No plugin-defined widget, timer or filter may survive disable.
        const auto hats = _hats;
        const auto overlays = _overlays;
        _hats.clear();
        _overlays.clear();
        for (const auto& hat : hats) delete hat.data();
        for (const auto& overlay : overlays) delete overlay.data();
    }

    void loadSettings()
    {
        if (!_optionsHost)
            return;
        _sizePercent = qBound(MinimumSizePercent,
            _optionsHost->getPluginOption(QStringLiteral("sizePercent"), DefaultSizePercent).toInt(),
            MaximumSizePercent);
        _intensityPercent = qBound(MinimumIntensityPercent,
            _optionsHost->getPluginOption(QStringLiteral("intensityPercent"), DefaultIntensityPercent).toInt(),
            MaximumIntensityPercent);
        _framesPerSecond = qBound(MinimumFramesPerSecond,
            _optionsHost->getPluginOption(QStringLiteral("framesPerSecond"), DefaultFramesPerSecond).toInt(),
            MaximumFramesPerSecond);
        restoreOptions();
    }

    void saveSettings()
    {
        if (!_optionsHost)
            return;
        _optionsHost->setPluginOption(QStringLiteral("sizePercent"), _sizePercent);
        _optionsHost->setPluginOption(QStringLiteral("intensityPercent"), _intensityPercent);
        _optionsHost->setPluginOption(QStringLiteral("framesPerSecond"), _framesPerSecond);
    }

    void applySettings()
    {
        for (const auto& overlay : _overlays) {
            if (overlay)
                overlay->applySettings(_sizePercent, _intensityPercent, _framesPerSecond);
        }
    }

    QString snowActionText() const
    {
        return _snowEnabled ? tr("Turn off snow (right-click for presets)")
                            : tr("Turn on snow (right-click for presets)");
    }

    void showSnowMenu(SnowHat* hat, const QPoint& pos)
    {
        if (!_seasonAvailable || !hat->isVisible())
            return;
        auto* menu = new QMenu(hat);
        connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
        auto* group = new QActionGroup(menu);
        group->setExclusive(true);
        const auto addPreset = [this, menu, group](const QString& text, bool checked,
                                                   int size, int intensity) {
            auto* action = menu->addAction(text);
            group->addAction(action);
            action->setCheckable(true);
            action->setChecked(checked);
            connect(action, &QAction::triggered, this, [this, size, intensity] {
                if (size) enablePreset(size, intensity);
                else setSnowEnabled(false);
            });
        };
        addPreset(tr("Off"), !_snowEnabled, 0, 0);
        addPreset(tr("Light snow"), _snowEnabled && _sizePercent == DefaultSizePercent
                    && _intensityPercent == DefaultIntensityPercent,
                  DefaultSizePercent, DefaultIntensityPercent);
        addPreset(tr("Heavy snow"), _snowEnabled && _sizePercent == MaximumSizePercent
                    && _intensityPercent == MaximumIntensityPercent,
                  MaximumSizePercent, MaximumIntensityPercent);
        menu->popup(hat->mapToGlobal(pos));
    }

    void toggleSnow()
    {
        if (!_seasonAvailable)
            return;
        if (_snowEnabled)
            setSnowEnabled(false);
        else
            enablePreset(DefaultSizePercent, DefaultIntensityPercent);
    }

    void setSnowEnabled(bool enabled)
    {
        if (!_enabled || !_seasonAvailable)
            return;
        _snowEnabled = enabled;
        for (const auto& overlay : _overlays) {
            if (overlay)
                overlay->setSnowActive(enabled);
        }
        for (const auto& hat : _hats) {
            if (hat)
                hat->setSeasonState(true, enabled, snowActionText());
        }
    }

    void enablePreset(int size, int intensity)
    {
        if (!_enabled || !_seasonAvailable)
            return;
        _sizePercent = size;
        _intensityPercent = intensity;
        saveSettings();
        restoreOptions();
        applySettings();
        setSnowEnabled(true);
    }

    void refreshSeason()
    {
        if (!_enabled)
            return;
        const bool available = seasonAvailable();
        if (available != _seasonAvailable) {
            _seasonAvailable = available;
            if (available) {
                qApp->installEventFilter(this);
                for (auto* window : QApplication::topLevelWidgets()) {
                    if (isRosterWindow(window))
                        attachWindow(window);
                }
            } else {
                qApp->removeEventFilter(this);
                clearWidgets();
            }
        }
        _calendarTimer.start(untilNextLocalMidnight(QDateTime::currentDateTime()));
    }

    QTimer _calendarTimer;
    QHash<QWidget*, QPointer<SnowHat>> _hats;
    QHash<QWidget*, QPointer<SnowOverlay>> _overlays;
    QPointer<QSpinBox> _sizeEdit, _intensityEdit, _fpsEdit;
    OptionAccessingHost* _optionsHost = nullptr;
    int _sizePercent = DefaultSizePercent;
    int _intensityPercent = DefaultIntensityPercent;
    int _framesPerSecond = DefaultFramesPerSecond;
    bool _enabled = false;
    bool _snowEnabled = true;
    bool _seasonAvailable = false;
};

#include "SeasonalSnowPlugin.moc"
