TEMPLATE = app
TARGET = tst_characters_layout
CONFIG += testcase c++17
QT += widgets testlib

INCLUDEPATH += $$PWD/../../src $$PWD/../../src/corelib
CORELIB_DIR = $$clean_path($$PWD/../../src/_build)
mac: CORELIB_DIR = $$CORELIB_DIR/starcapp.app/Contents/Frameworks
LIBS += -L$$CORELIB_DIR -lcorelib
QMAKE_RPATHDIR += $$CORELIB_DIR
SOURCES += tst_characters_layout.cpp
