TEMPLATE = app
TARGET = tst_pdf_import
CONFIG += testcase c++17
QT += gui testlib

EXTRACTION = $$PWD/../../src/3rd_party/pdftextextraction/TextExtraction/lib
PDFWRITER = $$PWD/../../src/3rd_party/pdfhummus/PDFWriter
INCLUDEPATH += $$EXTRACTION $$PDFWRITER

SOURCES += tst_pdf_import.cpp \
    $$EXTRACTION/text-composition/TextComposer.cpp \
    $$EXTRACTION/math/Transformations.cpp \
    $$EXTRACTION/bidi/BidiConversion.cpp \
    $$PDFWRITER/PDFRectangle.cpp
