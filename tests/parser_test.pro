QT = core
CONFIG += console c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = parser_test
INCLUDEPATH += ../src
SOURCES += parser_test.cpp ../src/youtubeurl.cpp ../src/youtubeparser.cpp
HEADERS += ../src/youtubeitem.h ../src/youtubeurl.h ../src/youtubeparser.h
