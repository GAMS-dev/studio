TEMPLATE = app

include(../tests.pri)

INCLUDEPATH +=  \
        $$SRCPATH

HEADERS += \
    $$SRCPATH/reference/reference.h \
    $$SRCPATH/reference/filereferenceitem.h \
    $$SRCPATH/reference/symbolreferenceitem.h \
    $$SRCPATH/reference/symboldatatype.h \
    $$SRCPATH/reference/referencedatatype.h \
    $$SRCPATH/encoding.h \
    testreference.h

SOURCES += \
    $$SRCPATH/reference/reference.cpp \
    $$SRCPATH/reference/filereferenceitem.cpp \
    $$SRCPATH/reference/symbolreferenceitem.cpp \
    $$SRCPATH/reference/symboldatatype.cpp \
    $$SRCPATH/reference/referencedatatype.cpp \
    $$SRCPATH/encoding.cpp \
    testreference.cpp
