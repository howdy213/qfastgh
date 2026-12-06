include(../../deps/WECore/WEPaths.pri)

QT += core gui widgets
QT += svg network
CONFIG += c++20

TEMPLATE = lib
CONFIG += plugin
TARGET = qfastgh

LIBS += -luser32 -lshell32

win32 {
    CONFIG(debug, debug|release) {
        DESTDIR  = ../../src/debug/$$WE_PACKAGES_DIR/fastgh
    } else {
        DESTDIR  = ../../src/release/$$WE_PACKAGES_DIR/fastgh
    }
}
win32:CONFIG(release, debug|release): LIBS += -L../../src/release -lwecore
else:win32:CONFIG(debug, debug|release): LIBS += -L../../src/debug -lwecore
unix {
    target.path = $$[QT_INSTALL_PLUGINS]/generic
}
!isEmpty(target.path): INSTALLS += target
INCLUDEPATH += ../../deps/WECore/include
include(../../deps/WECore/WECore.pri)

SOURCES +=  \
    qfastghplugin.cpp \
    qfastghpage.cpp \
    ghconfig.cpp \
    ghservice.cpp \
    ghmainview.cpp \
    ghworkspace.cpp \
    ghrepolistview.cpp \
    ghmirrorview.cpp \
    ghdownloadview.cpp \
    ghsettingsview.cpp

HEADERS +=  \
    qfastghplugin.h \
    qfastghpage.h \
    qfastghinterface.h \
    qfastghuuid.h \
    ghmodel.h \
    ghconfig.h \
    ghservice.h \
    ghmainview.h \
    ghworkspace.h \
    ghrepolistview.h \
    ghmirrorview.h \
    ghdownloadview.h \
    ghsettingsview.h

RESOURCES += \
    resources.qrc

DISTFILES += \
    metadata.json
