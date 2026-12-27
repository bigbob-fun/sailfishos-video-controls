TEMPLATE = lib
TARGET = bigbobfunmediastreams
CONFIG += qt plugin c++11 link_pkgconfig
QT += qml dbus multimedia multimedia-private
PKGCONFIG += gstreamer-1.0
LIBS += -lqgsttools_p

SOURCES += src/mediastreams.cpp src/screencontrols.cpp src/plugin.cpp
HEADERS += src/mediastreams.h src/screencontrols.h src/brightnessmapping.h

target.path = $$[QT_INSTALL_QML]/bigbob/fun/mediastreams
qmldir.files = src/qmldir
qmldir.path = $$target.path
INSTALLS += target qmldir
