QT += core gui testlib quick

CONFIG += c++20 console
CONFIG -= app_bundle

TARGET = theme_tests
TEMPLATE = app

INCLUDEPATH += $$PWD/../src

SOURCES += \
    theme_tests.cpp \
    $$PWD/../src/theme.cpp

HEADERS += $$PWD/../src/theme.h
