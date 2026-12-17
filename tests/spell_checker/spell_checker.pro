TEMPLATE = app
TARGET = tst_spell_checker
CONFIG += testcase c++17
QT += testlib
QT -= gui

INCLUDEPATH += $$PWD/../../src/corelib
CORELIB_DIR = $$clean_path($$PWD/../../src/_build)
mac:CORELIB_DIR = $$CORELIB_DIR/starcapp.app/Contents/Frameworks
LIBS += -L$$CORELIB_DIR -lcorelib
QMAKE_RPATHDIR += $$CORELIB_DIR
SOURCES += tst_spell_checker.cpp
