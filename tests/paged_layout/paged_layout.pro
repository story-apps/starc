TEMPLATE = app
TARGET = tst_paged_layout
CONFIG += testcase c++17
QT += widgets gui-private core-private testlib

LAYOUT_DIR = $$PWD/../../src/corelib/utils/3rd_party/qt_text_layout
INCLUDEPATH += $$LAYOUT_DIR $$PWD/../../src/corelib
HEADERS += $$LAYOUT_DIR/paged_text_layout.h
SOURCES += tst_paged_layout.cpp \
           $$LAYOUT_DIR/paged_text_layout.cpp
