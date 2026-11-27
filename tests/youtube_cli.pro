QT = core network
CONFIG += console c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = youtube_cli
INCLUDEPATH += ../src
SOURCES += youtube_cli.cpp ../src/youtubeurl.cpp ../src/youtubeparser.cpp ../src/youtubeclient.cpp
HEADERS += ../src/youtubeitem.h ../src/youtubeurl.h ../src/youtubeparser.h ../src/youtubeclient.h
