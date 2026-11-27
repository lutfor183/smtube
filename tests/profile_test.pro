QT = core
CONFIG += console c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = profile_test
INCLUDEPATH += ../src
SOURCES += profile_test.cpp ../src/userprofile.cpp
HEADERS += ../src/userprofile.h ../src/youtubeitem.h
