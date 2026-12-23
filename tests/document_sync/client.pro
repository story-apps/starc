TEMPLATE = app
TARGET = tst_client
CONFIG += testcase console c++17
QT += concurrent widgets multimedia network sql xml testlib
ROOT = $$clean_path($$PWD/../../src)
CLOUD = $$ROOT/cloud
INCLUDEPATH += $$ROOT $$ROOT/corelib $$ROOT/3rd_party/webloader/src $$CLOUD
include($$CLOUD/cloud.pri)
SOURCES -= $$CLOUD/cloud_service_client.cpp
SOURCES += tst_client.cpp
LIBS += -L$$ROOT/_build/libs -lwebloader -L$$ROOT/_build -lcorelib
QMAKE_RPATHDIR += $$ROOT/_build $$ROOT/_build/libs
