TEMPLATE = app
TARGET = tst_dialogue_tables
CONFIG += testcase c++17
QT += widgets testlib

INCLUDEPATH += $$PWD/../../src $$PWD/../../src/corelib $$PWD/../../src/core
STARC_BUILD = $$clean_path($$PWD/../../src/_build)
mac {
    CORELIB_DIR = $$STARC_BUILD/starcapp.app/Contents/Frameworks
    PLUGINS_DIR = $$STARC_BUILD/starcapp.app/Contents/PlugIns
} else {
    CORELIB_DIR = $$STARC_BUILD
    PLUGINS_DIR = $$STARC_BUILD/plugins
}
LIBS += -L$$PLUGINS_DIR -laudioplaytextplugin -lstageplaytextplugin -lcomicbooktextplugin \
         -lscreenplaytextplugin -lscreenplaytreatmentplugin -lnoveltextplugin \
         -lnoveloutlineplugin -lsimpletextplugin -ltitlepageplugin \
         -L$$CORELIB_DIR -lcorelib
QMAKE_RPATHDIR += $$CORELIB_DIR $$PLUGINS_DIR $$STARC_BUILD/libs
SOURCES += tst_dialogue_tables.cpp
