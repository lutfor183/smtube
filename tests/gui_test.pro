QT += network widgets gui
CONFIG += console c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = gui_test

DEFINES += USE_PLAYERS STYLE_SWITCHING CODEDOWNLOADER FONT_CHANGE USE_YT_DL USE_QPROCESS ABOUT_DIALOG SELECT_RESOLUTION USE_CONFIG_DIALOG HDPI_SUPPORT OS_UNIX_NOT_MAC

INCLUDEPATH += ../src
HEADERS += ../src/browserwindow.h ../src/youtubeitem.h ../src/youtubeurl.h ../src/youtubeparser.h \
           ../src/youtubeclient.h ../src/thumbnailcache.h ../src/userprofile.h ../src/videolistdelegate.h \
           ../src/players.h ../src/desktopinfo.h ../src/version.h \
           ../src/configdialog.h ../src/playerdialog.h ../src/about.h \
           ../src/filechooser.h ../src/lineedit_with_icon.h ../src/myscroller.h
SOURCES += gui_test.cpp ../src/browserwindow.cpp ../src/youtubeurl.cpp ../src/youtubeparser.cpp \
           ../src/youtubeclient.cpp ../src/thumbnailcache.cpp ../src/userprofile.cpp ../src/videolistdelegate.cpp \
           ../src/players.cpp ../src/desktopinfo.cpp ../src/version.cpp \
           ../src/configdialog.cpp ../src/playerdialog.cpp ../src/about.cpp \
           ../src/filechooser.cpp ../src/lineedit_with_icon.cpp ../src/myscroller.cpp
FORMS += ../src/configdialog.ui ../src/playerdialog.ui ../src/about.ui
RESOURCES += ../src/smtube_icons.qrc
