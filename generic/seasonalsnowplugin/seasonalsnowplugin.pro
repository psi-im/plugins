isEmpty(PSISDK) {
    include(../../psiplugin.pri)
} else {
    include($$PSISDK/plugins/psiplugin.pri)
}
QT += widgets
CONFIG += c++17
SOURCES += SeasonalSnowPlugin.cpp
HEADERS += SnowHat.h SnowSeason.h SnowSettings.h SnowSprites.h
