// SPDX-License-Identifier: GPL-3.0-only
#include <QtTest/QtTest>
#include <QAbstractButton>
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QImage>
#include <QMenu>
#include <QAction>
#include <QMainWindow>
#include <QPluginLoader>
#include <QPointer>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <QPushButton>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QTreeView>
#include <QWindow>
#ifdef Q_OS_WIN
#include <QCursor>
#include <QScreen>
#include <windows.h>
#endif
#include <memory>

#include "optionaccessinghost.h"
#include "optionaccessor.h"
#include "psiplugin.h"
#include "SnowSeason.h"
#include "SnowSettings.h"
#include "SnowSprites.h"

namespace {
class FakeOptions final : public OptionAccessingHost
{
public:
    QVariantMap values;
    void setPluginOption(const QString& key, const QVariant& value) override { values.insert(key, value); }
    QVariant getPluginOption(const QString& key, const QVariant& fallback) override
    { return values.value(key, fallback); }
    void setGlobalOption(const QString&, const QVariant&) override {}
    QVariant getGlobalOption(const QString&) override { return {}; }
    void addSettingPage(OAH_PluginOptionsTab*) override {}
    void removeSettingPage(OAH_PluginOptionsTab*) override {}
};

class RosterWindow : public QMainWindow
{
public:
    RosterWindow()
    {
        setObjectName(QStringLiteral("MainWin"));
        auto* central = new QWidget;
        auto* layout = new QVBoxLayout(central);
        frame = new QWidget;
        frame->setObjectName(QStringLiteral("RosterAvatarFrame"));
        avatarLayout = new QHBoxLayout(frame);
        avatarLayout->setContentsMargins(3, 3, 3, 3);
        avatarLayout->setSpacing(0);
        auto* avatar = new QLabel;
        avatar->setObjectName(QStringLiteral("lb_avatar"));
        avatar->setFixedSize(48, 48);
        avatarLayout->addWidget(avatar);
        avatarLayout->addWidget(new QLabel(QStringLiteral("Nickname")), 1);
        layout->addWidget(frame);
        layout->addStretch();
        setCentralWidget(central);
        resize(420, 560);
    }
    QWidget* frame = nullptr;
    QHBoxLayout* avatarLayout = nullptr;
};

QWidget* overlayFor(QWidget& window)
{
    return window.findChild<QWidget*>(QStringLiteral("seasonalSnowOverlay"));
}
QAbstractButton* hatFor(QWidget& window)
{
    return window.findChild<QAbstractButton*>(QStringLiteral("seasonalSnowHat"));
}
} // namespace

class SeasonalSnowTest : public QObject
{
    Q_OBJECT
private slots:
    void activatesOnlyDuringHolidaySeason()
    {
        using SeasonalSnow::activeOn;
        QVERIFY(!activeOn(QDate(2026, 12, 23)));
        QVERIFY(activeOn(QDate(2026, 12, 24)));
        QVERIFY(activeOn(QDate(2026, 12, 31)));
        QVERIFY(activeOn(QDate(2027, 1, 1)));
        QVERIFY(activeOn(QDate(2027, 1, 7)));
        QVERIFY(!activeOn(QDate(2027, 1, 8)));
        QVERIFY(!activeOn(QDate(2026, 10, 14)));
        QVERIFY(!activeOn(QDate()));
    }

    void schedulesDailyLocalDateCheck()
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QDateTime now(QDate(2026, 12, 24), QTime(11, 30),
                            QTimeZone::systemTimeZone());
#else
        const QDateTime now(QDate(2026, 12, 24), QTime(11, 30),
                            Qt::LocalTime);
#endif
        const int remaining =
            SeasonalSnow::untilNextLocalMidnight(now);
        QVERIFY(remaining > 11 * 3600 * 1000);
        QVERIFY(remaining <= 13 * 3600 * 1000);
    }

    void snowSettingsScaleSizeAndPopulation()
    {
        using namespace SeasonalSnow;
        QCOMPARE(DefaultSizePercent, 150);
        QCOMPARE(DefaultIntensityPercent, 100);
        QCOMPARE(radiusScale(DefaultSizePercent), 1.5);
        QCOMPARE(flakeCountForArea(800, 600, 100), 9);
        QCOMPARE(flakeCountForArea(800, 600, 200), 18);
        QCOMPARE(flakeCountForArea(800, 600, 25), 2);
        QCOMPARE(flakeCountForArea(0, 600, 250), 0);
    }

    void spritesRepeatAndReuseExactlyOneRotationSector()
    {
        using namespace SeasonalSnow;
        QCOMPARE(SpriteSizeCount, 3);
        QCOMPARE(SpriteAngleCount, 60);
        QCOMPARE(spriteAngle(0), 0);
        QCOMPARE(spriteAngle(59.6), 0);
        QCOMPARE(spriteAngle(-1), 59);
        for (int angle = 0; angle < SpriteAngleCount; ++angle) {
            QCOMPARE(spriteAngle(angle + 60), angle);
            QCOMPARE(spriteAngle(angle - 360), angle);
        }

        SnowSprites sprites;
        const QColor frost(235, 245, 255, 90);
        QVERIFY(sprites.configure(150, 1.0, frost));
        QVERIFY(!sprites.configure(150, 1.0, frost));
        QSize previousSize;
        for (int size = 0; size < SpriteSizeCount; ++size) {
            const auto& first = sprites.frame(size, 0);
            QVERIFY(!first.isNull());
            if (size > 0)
                QVERIFY(first.width() > previousSize.width());
            previousSize = first.size();
            const auto key = first.cacheKey();
            QCOMPARE(sprites.frame(size, spriteAngle(60)).cacheKey(), key);
            for (int angle = 0; angle < SpriteAngleCount; ++angle) {
                const auto& frame = sprites.frame(size, angle);
                QCOMPARE(frame.size(), previousSize);
                QCOMPARE(sprites.frame(size, angle).cacheKey(), frame.cacheKey());
                const auto image = frame.toImage();
                // Every edge remains transparent at every rotation.
                for (int x = 0; x < image.width(); ++x) {
                    QCOMPARE(image.pixelColor(x, 0).alpha(), 0);
                    QCOMPARE(image.pixelColor(x, image.height() - 1).alpha(), 0);
                }
                for (int y = 0; y < image.height(); ++y) {
                    QCOMPARE(image.pixelColor(0, y).alpha(), 0);
                    QCOMPARE(image.pixelColor(image.width() - 1, y).alpha(), 0);
                }
            }
        }
        const auto oldKey = sprites.frame(2, 0).cacheKey();
        QVERIFY(sprites.configure(150, 1.5, frost));
        const auto& hiDpi = sprites.frame(2, 0);
        QCOMPARE(hiDpi.devicePixelRatioF(), qreal(1.5));
        QVERIFY(hiDpi.cacheKey() != oldKey);
        const auto target = sprites.rect(2, QPointF(10.2, 20.1));
        QCOMPARE(qRound(target.width() * 1.5), hiDpi.width());
        QCOMPARE(qRound(target.height() * 1.5), hiDpi.height());
        QVERIFY(qAbs(target.x() * 1.5 - qRound(target.x() * 1.5)) < 0.0001);
        QVERIFY(qAbs(target.y() * 1.5 - qRound(target.y() * 1.5)) < 0.0001);
        const auto hiDpiKey = hiDpi.cacheKey();
        QVERIFY(sprites.configure(150, 1.5, QColor(75, 100, 130, 66)));
        QVERIFY(sprites.frame(2, 0).cacheKey() != hiDpiKey);
        const auto previousWidth = sprites.frame(2, 0).width();
        QVERIFY(sprites.configure(300, 1.5, frost));
        QVERIFY(sprites.frame(2, 0).width() > previousWidth);
    }


    void nativeSiblingClickThrough_data()
    {
        QTest::addColumn<bool>("nativeBeforeEnable");
        QTest::newRow("native-before-overlay") << true;
        QTest::newRow("native-after-overlay") << false;
    }

    void nativeSiblingClickThrough()
    {
        QFETCH(bool, nativeBeforeEnable);
        qputenv("PSI_SNOW_PREVIEW", "1");
        FakeOptions options;
        QPluginLoader loader(qEnvironmentVariable("SEASONAL_SNOW_PLUGIN"));
        loader.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        auto* object = loader.instance();
        QVERIFY2(object, qPrintable(loader.errorString()));
        auto* plugin = qobject_cast<PsiPlugin*>(object);
        auto* accessor = qobject_cast<OptionAccessor*>(object);
        QVERIFY(plugin && accessor);
        auto unload = qScopeGuard([&] {
            plugin->disable();
            loader.unload();
        });
        accessor->setOptionAccessingHost(&options);

        RosterWindow roster;
        auto* layout = qobject_cast<QVBoxLayout*>(roster.centralWidget()->layout());
        auto* tree = new QTreeView;
        auto* button = new QPushButton(QStringLiteral("Click"));
        layout->addWidget(tree);
        layout->addWidget(button);
        QSignalSpy clicks(button, &QPushButton::clicked);
#ifdef Q_OS_WIN
        const bool nativeInput = QGuiApplication::platformName() == QLatin1String("windows");
        if (nativeInput) {
            // A hosted runner can start with other windows in front. Keep this
            // isolated input-test target on screen and above unrelated windows.
            roster.setWindowFlag(Qt::WindowStaysOnTopHint);
            const auto available = QGuiApplication::primaryScreen()->availableGeometry();
            roster.move(available.center() - QPoint(roster.width() / 2, roster.height() / 2));
        }
#endif
        roster.show();
        roster.raise();
        roster.activateWindow();
#ifdef Q_OS_WIN
        if (nativeInput && !QTest::qWaitForWindowExposed(&roster, 500)) {
            // Some Windows runners do not deliver the first expose notification.
            // Re-show once; the mandatory baseline OS click below, not the
            // expose notification, proves that input can reach the test window.
            roster.hide();
            roster.show();
            roster.raise();
            roster.activateWindow();
        }
        auto click = [&](const char* stage) {
            qInfo() << stage;
            const QPoint target = button->mapToGlobal(button->rect().center());
            QCursor::setPos(target);
            QTRY_COMPARE(QCursor::pos(), target);
            auto hitsRoster = [&] {
                POINT cursor;
                return GetCursorPos(&cursor)
                    && GetAncestor(WindowFromPoint(cursor), GA_ROOT)
                        == reinterpret_cast<HWND>(roster.internalWinId());
            };
            QTRY_VERIFY_WITH_TIMEOUT(hitsRoster(), 5000);
            const int before = clicks.count();
            INPUT events[2] = {};
            events[0].type = events[1].type = INPUT_MOUSE;
            events[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            events[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
            QCOMPARE(SendInput(2, events, sizeof(INPUT)), UINT(2));
            QTRY_COMPARE_WITH_TIMEOUT(clicks.count(), before + 1, 2000);
        };
        if (nativeInput) click("baseline");
#endif
        // Psi's old Windows mouse tracking workaround calls viewport()->winId().
        // Qt also promotes sibling widgets to native windows in this case.
        if (nativeBeforeEnable) tree->viewport()->winId();
        QVERIFY(plugin->enable());
        QTRY_VERIFY(overlayFor(roster));
        QPointer<QWidget> overlay = overlayFor(roster);
        QTRY_VERIFY(overlay->isVisible());
        if (!nativeBeforeEnable) tree->viewport()->winId();
        QTRY_VERIFY(overlay->testAttribute(Qt::WA_NativeWindow));
        QTRY_VERIFY(overlay->windowHandle());
        QVERIFY(overlay->testAttribute(Qt::WA_TransparentForMouseEvents));
        QVERIFY(overlay->windowHandle()->flags().testFlag(Qt::WindowTransparentForInput));
#ifdef Q_OS_WIN
        if (nativeInput) {
            QTRY_VERIFY(overlay->findChild<QTimer*>(QStringLiteral("seasonalSnowFrameTimer"))->isActive());
            click("snow with native siblings");
            roster.resize(500, 640);
            QTRY_COMPARE(overlay->geometry(), roster.rect());
            click("snow after resize");
        }
#endif
        QVERIFY(plugin->disable());
        QVERIFY(overlay.isNull());
#ifdef Q_OS_WIN
        if (nativeInput) {
            click("snow disabled");
            QCOMPARE(clicks.count(), 4);
        }
#endif
        unload.dismiss();
        QVERIFY2(loader.unload(), qPrintable(loader.errorString()));
        qunsetenv("PSI_SNOW_PREVIEW");
    }

    void pluginLifecycleAndPresets()
    {
        qputenv("PSI_SNOW_PREVIEW", "1");
        FakeOptions options;
        options.values.insert(QStringLiteral("sizePercent"), 200);
        QPluginLoader loader(qEnvironmentVariable("SEASONAL_SNOW_PLUGIN"));
        loader.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        auto* object = loader.instance();
        QVERIFY2(object, qPrintable(loader.errorString()));
        auto* plugin = qobject_cast<PsiPlugin*>(object);
        auto* accessor = qobject_cast<OptionAccessor*>(object);
        QVERIFY(plugin);
        QVERIFY(accessor);
        accessor->setOptionAccessingHost(&options);

        RosterWindow roster;
        roster.show();
        QWidget unrelated;
        unrelated.show();
        QVERIFY(plugin->enable());
        QTRY_VERIFY(overlayFor(roster));
        QTRY_VERIFY(hatFor(roster));
        auto* overlay = overlayFor(roster);
        auto* hat = hatFor(roster);
        QTRY_VERIFY(overlay->isVisible());
        QTRY_VERIFY(hat->isVisible());
        QCOMPARE(overlay->property("snowflakeSizePercent").toInt(), 200);
        QVERIFY(overlay->testAttribute(Qt::WA_TransparentForMouseEvents));
        QVERIFY(!hat->mask().isEmpty());
        QCOMPARE(roster.avatarLayout->count(), 3);
        QVERIFY(!overlayFor(unrelated));
        auto* frameTimer = overlay->findChild<QTimer*>(QStringLiteral("seasonalSnowFrameTimer"));
        QVERIFY(frameTimer);
        QTRY_VERIFY(frameTimer->isActive());
        auto* calendarTimer = object->findChild<QTimer*>(QStringLiteral("seasonalSnowCalendarTimer"));
        QVERIFY(calendarTimer && calendarTimer->isSingleShot() && calendarTimer->isActive());

        // Clicking the hat pauses only animation; clicking again selects
        // Light snow, persists its parameters, and restarts the timer.
        hat->click();
        QTRY_VERIFY(!frameTimer->isActive());
        QVERIFY(!overlay->isVisible());
        QVERIFY(hat->isVisible());
        hat->click();
        QTRY_VERIFY(frameTimer->isActive());
        QCOMPARE(options.values.value(QStringLiteral("sizePercent")).toInt(), SeasonalSnow::DefaultSizePercent);

        QVERIFY(QMetaObject::invokeMethod(hat, "customContextMenuRequested",
                                          Q_ARG(QPoint, hat->rect().center())));
        auto* menu = hat->findChild<QMenu*>();
        QVERIFY(menu);
        QCOMPARE(menu->actions().size(), 3);
        menu->actions().last()->trigger();
        QCOMPARE(overlay->property("snowflakeSizePercent").toInt(), SeasonalSnow::MaximumSizePercent);
        QCOMPARE(options.values.value(QStringLiteral("intensityPercent")).toInt(),
                 SeasonalSnow::MaximumIntensityPercent);
        menu->close();

        std::unique_ptr<QWidget> form(plugin->options());
        auto* size = form->findChild<QSpinBox*>(QStringLiteral("snowSize"));
        auto* intensity = form->findChild<QSpinBox*>(QStringLiteral("snowIntensity"));
        auto* fps = form->findChild<QSpinBox*>(QStringLiteral("snowFps"));
        QVERIFY(size && intensity && fps);
        size->setValue(300);
        intensity->setValue(250);
        fps->setValue(30);
        plugin->applyOptions();
        QCOMPARE(overlay->property("snowflakeSizePercent").toInt(), 300);
        QCOMPARE(options.values.value(QStringLiteral("intensityPercent")).toInt(), 250);
        QCOMPARE(frameTimer->interval(), 33);

        roster.frame->hide();
        QTRY_VERIFY(!hat->isVisible());
        roster.frame->show();
        QTRY_VERIFY(hat->isVisible());
        roster.hide();
        QTRY_VERIFY(!frameTimer->isActive());
        roster.show();
        QTRY_VERIFY(frameTimer->isActive());

        // Windows that appear after enable are attached on their first Show.
        {
            RosterWindow later;
            later.show();
            QTRY_VERIFY(overlayFor(later));
            QTRY_VERIFY(hatFor(later));
        }

        QPointer<QWidget> overlayGuard(overlay);
        QPointer<QAbstractButton> hatGuard(hat);
        QVERIFY(plugin->disable());
        QVERIFY(overlayGuard.isNull());
        QVERIFY(hatGuard.isNull());
        QCOMPARE(roster.avatarLayout->count(), 2);
        QVERIFY(!calendarTimer->isActive());
        QVERIFY(plugin->enable());
        QTRY_VERIFY(overlayFor(roster));
        QCOMPARE(overlayFor(roster)->property("snowflakeSizePercent").toInt(), 300);
        QVERIFY(plugin->disable());
        form.reset();
        QVERIFY2(loader.unload(), qPrintable(loader.errorString()));
        qunsetenv("PSI_SNOW_PREVIEW");
    }
};

QTEST_MAIN(SeasonalSnowTest)
#include "SeasonalSnowTest.moc"
