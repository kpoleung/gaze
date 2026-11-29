QT += core gui quick quickcontrols2

CONFIG += c++20 link_pkgconfig
PKGCONFIG += wayland-client

TARGET = gaze
TEMPLATE = app

# The virtual pointer protocol is not shipped with wayland-protocols, so the
# XML lives in this repo and wayland-scanner turns it into C at build time.
VL_DIR = $$PWD/src/wlr-protocols
VL_XML = $$VL_DIR/wlr-virtual-pointer-unstable-v1.xml
VL_HDR = $$OUT_PWD/wlr-virtual-pointer-unstable-v1-code.h
VL_SRC = $$OUT_PWD/wlr-virtual-pointer-unstable-v1-code.c

system(wayland-scanner client-header $$VL_XML $$VL_HDR)
system(wayland-scanner private-code $$VL_XML $$VL_SRC)

INCLUDEPATH += $$OUT_PWD

SOURCES += \
    src/main.cpp \
    src/backend.cpp \
    src/theme.cpp \
    src/wayland-pointer.cpp \
    $$VL_SRC

HEADERS += \
    src/backend.h \
    src/control.h \
    src/theme.h \
    src/wayland-pointer.h \
    $$VL_HDR

RESOURCES += src/resources.qrc

DESTDIR = $$PWD/build
