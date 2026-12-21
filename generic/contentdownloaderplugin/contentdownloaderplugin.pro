isEmpty(PSISDK) {
    include(../../psiplugin.pri)
} else {
    include($$PSISDK/plugins/psiplugin.pri)
}

QT += network xml

SOURCES += contentdownloader.cpp \
    cditemmodel.cpp \
    form.cpp \
    contentitem.cpp \
    skindownload.cpp
HEADERS += contentdownloader.h \
    cditemmodel.h \
    form.h \
    contentitem.h \
    skindownload.h \
    ../skinpackage.h
FORMS += form.ui 
OBJECTS_DIR = build
MOC_DIR = build
UI_DIR = build

