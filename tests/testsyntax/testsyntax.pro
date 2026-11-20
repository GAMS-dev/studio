TEMPLATE = app

include(../tests.pri)

INCLUDEPATH += $$SRCPATH \
               $$SRCPATH/syntax

HEADERS += \
    testsyntax.h \
    $$SRCPATH/syntax/blockcode.h \
    $$SRCPATH/syntax/blockdata.h \
    $$SRCPATH/syntax/syntaxcommon.h \
    $$SRCPATH/syntax/syntaxformats.h \
    $$SRCPATH/syntax/syntaxdeclaration.h \
    $$SRCPATH/syntax/syntaxidentifier.h \
    $$SRCPATH/syntax/syntaxengine.h \
    $$SRCPATH/syntax/syntaxworker.h \
    $$SRCPATH/syntax/syntaxhighlighter.h \
    $$SRCPATH/file/dynamicfile.h \
    $$SRCPATH/theme.h \
    $$SRCPATH/svgengine.h \
    $$SRCPATH/editors/sysloglocator.h \
    $$SRCPATH/editors/abstractsystemlogger.h \
    $$SRCPATH/editors/defaultsystemlogger.h \
    $$SRCPATH/search/searchcommon.h

SOURCES += \
    testsyntax.cpp \
    $$SRCPATH/syntax/blockdata.cpp \
    $$SRCPATH/syntax/syntaxformats.cpp \
    $$SRCPATH/syntax/syntaxdeclaration.cpp \
    $$SRCPATH/syntax/syntaxidentifier.cpp \
    $$SRCPATH/syntax/syntaxengine.cpp \
    $$SRCPATH/syntax/syntaxworker.cpp \
    $$SRCPATH/syntax/syntaxhighlighter.cpp \
    $$SRCPATH/settings.cpp \
    $$SRCPATH/commonpaths.cpp \
    $$SRCPATH/logger.cpp \
    $$SRCPATH/exception.cpp \
    $$SRCPATH/file/dynamicfile.cpp \
    $$SRCPATH/theme.cpp \
    $$SRCPATH/svgengine.cpp \
    $$SRCPATH/editors/sysloglocator.cpp \
    $$SRCPATH/editors/defaultsystemlogger.cpp \
    $$SRCPATH/search/searchcommon.cpp
