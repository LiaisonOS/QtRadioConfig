QT += core gui widgets network

TARGET   = QtRadioConfig
TEMPLATE = app
CONFIG  += c++17

# QtRadioConfig — LiaisonOS Radio Configuration, native Qt.
# Author: Sylvain Deguire (VA2OPS)

SOURCES += \
    main.cpp \
    MainWindow.cpp \
    RadioEditor.cpp \
    RadioStore.cpp \
    DeviceProbe.cpp \
    RigBind.cpp \
    RigTools.cpp

HEADERS += \
    Theme.h \
    RadioStore.h \
    DeviceProbe.h \
    RigBind.h \
    RigTools.h \
    RadioEditor.h \
    MainWindow.h
