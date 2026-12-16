TEMPLATE = app
CONFIG += testcase c++17
QT += widgets testlib

isEmpty(EDITOR): EDITOR = simple_text
!contains(EDITOR, "simple_text|screenplay_text|screenplay_treatment|novel_text|novel_outline") {
    error("Unknown editor $$EDITOR")
}
TARGET = tst_$$EDITOR
DEFINES += TEST_$$upper($$EDITOR)
PLUGIN = $$replace(EDITOR, _, )plugin

INCLUDEPATH += $$PWD/../../src $$PWD/../../src/corelib $$PWD/../../src/core
STARC_BUILD = $$clean_path($$PWD/../../src/_build)
mac {
    CORELIB_DIR = $$STARC_BUILD/starcapp.app/Contents/Frameworks
    PLUGINS_DIR = $$STARC_BUILD/starcapp.app/Contents/PlugIns
} else {
    CORELIB_DIR = $$STARC_BUILD
    PLUGINS_DIR = $$STARC_BUILD/plugins
}
LIBS += -L$$PLUGINS_DIR -l$$PLUGIN -L$$CORELIB_DIR -lcorelib
QMAKE_RPATHDIR += $$CORELIB_DIR $$PLUGINS_DIR $$STARC_BUILD/libs
SOURCES += tst_editor_viewport.cpp
