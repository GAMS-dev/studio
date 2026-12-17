QT += core widgets gui svg concurrent network printsupport

TARGET = studio
TEMPLATE = app
DESTDIR = bin
CONFIG += c++20
CONFIG -= qml_debug

# Precompiled header, can be switched off with qmake CONFIG+=no_pch
!no_pch {
    CONFIG += precompile_header
    PRECOMPILED_HEADER = pch.h
    PRECOMPILED_DIR = ../objects   # tests/tests.pri links studio_pch.obj from here (MSVC)
}
# Generate symbols can be switched on/off
with_symbols {
    CONFIG += force_debug_info
    unix: CONFIG += separate_debug_info
}

# Setup and include the GAMS distribution
include(../gamsdependency.pri)

INCLUDEPATH += $$PWD/../extern
include(../extern/dtoaloc/dtoaloc.pri)
include(../extern/engineapi/engineapi.pri)
include(../extern/yaml-cpp/yaml-cpp.pri)

OBJECTS_DIR=../objects
MOC_DIR=../objects

macx {
    # Build for the host architecture only. Without it, a universal Qt adds -Xarch_x86_64 flags
    # (e.g. for the precompiled header) that are unused on arm64 (and generate lots of warnings).
    QMAKE_APPLE_DEVICE_ARCHS = $$QMAKE_HOST.arch

# ! The icns-file is created from a folder named gams.iconset containing images in multiple sizes.
# ! On mac osX type the command: iconutil -c icns [base-folder]/gams.iconset to create gams.icns
    ICON = ../icons/studio.icns

    HEADERS += ../platform/macos/macoscocoabridge.h \
               ../platform/macos/macospathfinder.h

    SOURCES += ../platform/macos/macospathfinder.cpp

    OBJECTIVE_SOURCES += ../platform/macos/macoscocoabridge.mm

    LIBS += -framework AppKit

    MACOS_BUNDLE_ICONS.files = ../icons/database.icns
    MACOS_BUNDLE_ICONS.path = Contents/Resources
    QMAKE_BUNDLE_DATA += MACOS_BUNDLE_ICONS

    QMAKE_INFO_PLIST = ../platform/macos/info.plist
}
unix {
    LIBS += -ldl -lpthread
}
win32 {
    RC_FILE += ../platform/windows/studio.rc
    LIBS += -luser32 -lMpr -lDbghelp
    QMAKE_LFLAGS_RELEASE_WITH_DEBUGINFO += /OPT:ICF
}

# The following define makes your compiler emit warnings if you use
# any feature of Qt which as been marked as deprecated (the exact warnings
# depend on your compiler). Please consult the documentation of the
# deprecated API in order to know how to port your code away from it.
DEFINES += QT_DEPRECATED_WARNINGS

# You can also make your code fail to compile if you use deprecated APIs.
# In order to do so, uncomment the following line.
# You can also select to disable deprecated APIs only up to a certain version of Qt.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

SOURCES += \
    abstractview.cpp \
    dockwidget.cpp \
    application.cpp \
    autosavehandler.cpp \
    checkmenu.cpp \
    cleanupfiltermodel.cpp \
    commandlineparser.cpp \
    common.cpp \
    commonpaths.cpp \
    confirmdialog.cpp \
    connect/clickablelabel.cpp \
    connect/connect.cpp \
    connect/connectagent.cpp \
    connect/connectdata.cpp \
    connect/connectdataactiondelegate.cpp \
    connect/connectdataitem.cpp \
    connect/connectdatakeydelegate.cpp \
    connect/connectdatamodel.cpp \
    connect/connectdatavaluedelegate.cpp \
    connect/connecteditor.cpp \
    connect/connecterror.cpp \
    connect/connectschema.cpp \
    connect/schemadefinitionitem.cpp \
    connect/schemadefinitionmodel.cpp \
    connect/schemalistmodel.cpp \
    connect/treecellresizer.cpp \
    crash/crashhandler.cpp \
    crash/crashreport.cpp \
    editors/abstractedit.cpp \
    editors/abstracttextmapper.cpp \
    editors/codecompleter.cpp \
    editors/codeedit.cpp \
    editors/defaultsystemlogger.cpp \
    editors/editorhelper.cpp \
    editors/fastfilemapper.cpp \
    editors/logparser.cpp \
    editors/memorymapper.cpp \
    editors/navigationhistory.cpp \
    editors/navigationhistorylocator.cpp \
    editors/scrollmarks.cpp \
    editors/snippetcontrol.cpp \
    editors/sysloglocator.cpp \
    editors/systemlogedit.cpp \
    editors/textblankops.cpp \
    editors/textview.cpp \
    editors/textviewedit.cpp \
    encoding.cpp \
    encodingsdialog.cpp \
    engine/authmanager.cpp \
    engine/comboboxremovedelegate.cpp \
    engine/efieditor.cpp \
    engine/enginemanager.cpp \
    engine/engineprocess.cpp \
    engine/enginestartdialog.cpp \
    exception.cpp \
    file/dynamicfile.cpp \
    file/filechangedialog.cpp \
    file/fileevent.cpp \
    file/fileicon.cpp \
    file/filemeta.cpp \
    file/filemetarepo.cpp \
    file/filetype.cpp \
    file/gprimporter.cpp \
    file/pathrequest.cpp \
    file/pathselect.cpp \
    file/pexabstractnode.cpp \
    file/pexfilenode.cpp \
    file/pexgroupnode.cpp \
    file/pexlognode.cpp \
    file/projectcontextmenu.cpp \
    file/projectedit.cpp \
    file/projectfilterhandler.cpp \
    file/projectproxymodel.cpp \
    file/projectrepo.cpp \
    file/projecttreemodel.cpp \
    file/projecttreeview.cpp \
    file/recentdata.cpp \
    file/textfilesaver.cpp \
    file/treeitemdelegate.cpp \
    file/uncpath.cpp \
    fileeventhandler.cpp \
    filesystemmodel.cpp \
    filesystemwidget.cpp \
    filterlineedit.cpp \
    gamscom/continuouslinedata.cpp \
    gamscom/debugwidget.cpp \
    gamscom/pincontrol.cpp \
    gamscom/profiler.cpp \
    gamscom/server.cpp \
    gdxdiffdialog/filepathlineedit.cpp \
    gdxdiffdialog/gdxdiffdialog.cpp \
    gdxdiffdialog/gdxdiffprocess.cpp \
    gdxviewer/exportdialog.cpp \
    gdxviewer/exportdriver.cpp \
    gdxviewer/exportmodel.cpp \
    gdxviewer/filteruelmodel.cpp \
    gdxviewer/gdxsymbol.cpp \
    gdxviewer/gdxsymbolheaderview.cpp \
    gdxviewer/gdxsymboltablemodel.cpp \
    gdxviewer/gdxsymboltableview.cpp \
    gdxviewer/gdxsymbolview.cpp \
    gdxviewer/gdxsymbolviewstate.cpp \
    gdxviewer/gdxviewer.cpp \
    gdxviewer/gdxviewerstate.cpp \
    gdxviewer/chartdialog.cpp \
    gdxviewer/chartwidget.cpp \
    gdxviewer/heatmapdelegate.cpp \
    gdxviewer/labelfilter.cpp \
    gdxviewer/labelfilterdelegate.cpp \
    gdxviewer/labelfilterdialog.cpp \
    gdxviewer/labelfilterproxymodel.cpp \
    gdxviewer/nestedheaderview.cpp \
    gdxviewer/numericalformatcontroller.cpp \
    gdxviewer/quickselectlistview.cpp \
    gdxviewer/tableviewdomainmodel.cpp \
    gdxviewer/tableviewmodel.cpp \
    gdxviewer/valuefilterdialog.cpp \
    headerviewproxy.cpp \
    keys.cpp \
    logger.cpp \
    logtabcontextmenu.cpp \
    lxiviewer/lxiparser.cpp \
    lxiviewer/lxitreeitem.cpp \
    lxiviewer/lxitreemodel.cpp \
    lxiviewer/lxiviewer.cpp \
    main.cpp \
    maintabcontextmenu.cpp \
    mainwindow.cpp \
    miro/abstractmiroprocess.cpp \
    miro/mirocommon.cpp \
    miro/mirodeploydialog.cpp \
    miro/mirodeployprocess.cpp \
    miro/miroprocess.cpp \
    modeldialog/descriptiondialog.cpp \
    modeldialog/glbparser.cpp   \
    modeldialog/library.cpp     \
    modeldialog/libraryitem.cpp \
    modeldialog/librarymodel.cpp \
    modeldialog/modeldialog.cpp \
    modeldialog/tableview.cpp \
    msgbox.cpp \
    navigator/navigatorcontent.cpp \
    navigator/navigatordialog.cpp \
    navigator/navigatorlineedit.cpp \
    navigator/navigatormodel.cpp \
    neos/httpmanager.cpp \
    neos/neosmanager.cpp \
    neos/neosprocess.cpp \
    neos/neosstartdialog.cpp \
    neos/xmlrpc.cpp \
    networkmanager.cpp \
    numerics/doubleFormat.c \
    numerics/doubleformatter.cpp \
    option/commandline.cpp \
    option/configoptiondefinitionmodel.cpp \
    option/definitionitemdelegate.cpp \
    option/envvarcfgcompleterdelegate.cpp \
    option/envvarconfigeditor.cpp \
    option/envvartablemodel.cpp \
    option/solveroptiontablemodel.cpp \
    option/gamsparamtablemodel.cpp \
    option/configparamtablemodel.cpp \
    option/gamsconfigeditor.cpp \
    option/gamsoptiondefinitionmodel.cpp \
    option/gamsuserconfig.cpp \
    option/lineeditcompleteevent.cpp \
    option/option.cpp \
    option/optiondefinitionitem.cpp \
    option/optiondefinitionmodel.cpp \
    option/optionsortfilterproxymodel.cpp \
    option/optiontokenizer.cpp \
    option/optionitemdelegate.cpp \
    option/solveroptiondefinitionmodel.cpp \
    option/optionwidget.cpp \
    option/configparameditor.cpp \
    option/gamsparameditor.cpp \
    option/solveroptioneditor.cpp \
    option/gamsparameterwidget.cpp \
    pinviewwidget.cpp \
    process/abstractprocess.cpp \
    process/connectprocess.cpp \
    process/gamsaboutprocess.cpp \
    process/gamsgetkeyprocess.cpp \
    process/gamslibprocess.cpp  \
    process/gamsprobeprocess.cpp \
    process/gamsprocess.cpp     \
    process/gmsunzipprocess.cpp \
    process/gmszipprocess.cpp \
    reference/filereferenceitem.cpp \
    reference/filereferencewidget.cpp \
    reference/fileusedfilterproxymodel.cpp \
    reference/fileusedtreemodel.cpp \
    reference/reference.cpp \
    reference/referencedatatype.cpp \
    reference/referenceitemmodel.cpp \
    reference/referencetabstyle.cpp \
    reference/referencetreemodel.cpp \
    reference/referenceviewer.cpp \
    reference/sortedfileheaderview.cpp \
    reference/symboldatatype.cpp \
    reference/symbolreferenceitem.cpp \
    reference/symbolreferencewidget.cpp \
    reference/symboltablemodel.cpp \
    search/fileworker.cpp \
    search/findadapter.cpp \
    search/findwidget.cpp \
    search/findworker.cpp \
    search/result.cpp \
    search/resultitem.cpp \
    search/resultsview.cpp \
    search/resulttreeview.cpp \
    search/search.cpp \
    search/searchcommon.cpp \
    search/searchdialog.cpp \
    search/searchfilehandler.cpp \
    search/searchlocator.cpp \
    search/searchresultmodel.cpp \
    search/searchresultviewitemdelegate.cpp \
    search/searchworker.cpp \
    settings.cpp \
    settingsdialog.cpp \
    statuswidgets.cpp \
    support/checkforupdate.cpp \
    support/distributionvalidator.cpp \
    support/gamslicenseinfo.cpp         \
    support/gamslicensingdialog.cpp \
    support/licensebutton.cpp \
    support/licensefetcher.cpp \
    support/solverconfiginfo.cpp        \
    support/updatewidget.cpp \
    support/versioninfoloader.cpp \
    svgengine.cpp \
    syntax/blockdata.cpp \
    syntax/htmlconverter.cpp \
    syntax/syntaxdeclaration.cpp \
    syntax/syntaxengine.cpp \
    syntax/syntaxformats.cpp \
    syntax/syntaxhighlighter.cpp \
    syntax/syntaxidentifier.cpp \
    syntax/syntaxworker.cpp \
    syntax/systemloghighlighter.cpp \
    syntax/textmark.cpp \
    syntax/textmarkrepo.cpp \
    tabbarstyle.cpp \
    tabdialog.cpp \
    tabwidget.cpp \
    theme.cpp \
    themewidget.cpp \
    viewhelper.cpp \
    welcome/welcomepage.cpp \
    welcome/wplabel.cpp

HEADERS += \
    abstractview.h \
    dockwidget.h \
    application.h \
    autosavehandler.h \
    checkmenu.h \
    cleanupfiltermodel.h \
    commandlineparser.h \
    common.h \
    commonpaths.h \
    confirmdialog.h \
    connect/clickablelabel.h \
    connect/connect.h \
    connect/connectagent.h \
    connect/connectdata.h \
    connect/connectdataactiondelegate.h \
    connect/connectdataitem.h \
    connect/connectdatakeydelegate.h \
    connect/connectdatamodel.h \
    connect/connectdatavaluedelegate.h \
    connect/connecteditor.h \
    connect/connecterror.h \
    connect/connectschema.h \
    connect/schemadefinitionitem.h \
    connect/schemadefinitionmodel.h \
    connect/schemalistmodel.h \
    connect/treecellresizer.h \
    crash/crashhandler.h \
    crash/crashreport.h \
    editors/abstractedit.h \
    editors/abstractsystemlogger.h \
    editors/abstracttextmapper.h \
    editors/codecompleter.h \
    editors/codeedit.h \
    editors/defaultsnippets.h \
    editors/defaultsystemlogger.h \
    editors/editorhelper.h \
    editors/fastfilemapper.h \
    editors/logparser.h \
    editors/memorymapper.h \
    editors/navigationhistory.h \
    editors/navigationhistorylocator.h \
    editors/scrollmarks.h \
    editors/snippetcontrol.h \
    editors/sysloglocator.h \
    editors/systemlogedit.h \
    editors/textblankops.h \
    editors/textview.h \
    editors/textviewedit.h \
    encoding.h \
    encodingsdialog.h \
    engine/authmanager.h \
    engine/comboboxremovedelegate.h \
    engine/efieditor.h \
    engine/enginemanager.h \
    engine/engineprocess.h \
    engine/enginestartdialog.h \
    exception.h \
    file.h \
    file/dynamicfile.h \
    file/filechangedialog.h \
    file/fileevent.h \
    file/fileicon.h \
    file/filemeta.h \
    file/filemetarepo.h \
    file/filetype.h \
    file/gprimporter.h \
    file/pathrequest.h \
    file/pathselect.h \
    file/pexabstractnode.h \
    file/pexfilenode.h \
    file/pexgroupnode.h \
    file/pexlognode.h \
    file/projectcontextmenu.h \
    file/projectedit.h \
    file/projectfilterhandler.h \
    file/projectproxymodel.h \
    file/projectrepo.h \
    file/projecttreemodel.h \
    file/projecttreeview.h \
    file/recentdata.h \
    file/textfilesaver.h \
    file/treeitemdelegate.h \
    file/uncpath.h \
    fileeventhandler.h \
    filesystemmodel.h \
    filesystemwidget.h \
    filterlineedit.h \
    gamscom/continuouslinedata.h \
    gamscom/debugwidget.h \
    gamscom/pincontrol.h \
    gamscom/profiler.h \
    gamscom/server.h \
    gdxdiffdialog/filepathlineedit.h \
    gdxdiffdialog/gdxdiffdialog.h \
    gdxdiffdialog/gdxdiffprocess.h \
    gdxviewer/exportdialog.h \
    gdxviewer/exportdriver.h \
    gdxviewer/exportmodel.h \
    gdxviewer/filteruelmodel.h \
    gdxviewer/gdxsymbol.h \
    gdxviewer/gdxsymbolheaderview.h \
    gdxviewer/gdxsymboltablemodel.h \
    gdxviewer/gdxsymboltableview.h \
    gdxviewer/gdxsymbolview.h \
    gdxviewer/gdxsymbolviewstate.h \
    gdxviewer/gdxviewer.h \
    gdxviewer/gdxviewerstate.h \
    gdxviewer/chartdialog.h \
    gdxviewer/chartwidget.h \
    gdxviewer/heatmapdelegate.h \
    gdxviewer/labelfilter.h \
    gdxviewer/labelfilterdelegate.h \
    gdxviewer/labelfilterdialog.h \
    gdxviewer/labelfilterproxymodel.h \
    gdxviewer/nestedheaderview.h \
    gdxviewer/numericalformatcontroller.h \
    gdxviewer/quickselectlistview.h \
    gdxviewer/tableviewdomainmodel.h \
    gdxviewer/tableviewmodel.h \
    gdxviewer/valuefilter.h \
    gdxviewer/valuefilterdialog.h \
    headerviewproxy.h \
    keys.h \
    logger.h \
    logtabcontextmenu.h \
    lxiviewer/lxiparser.h \
    lxiviewer/lxitreeitem.h \
    lxiviewer/lxitreemodel.h \
    lxiviewer/lxiviewer.h \
    maintabcontextmenu.h \
    mainwindow.h \
    miro/abstractmiroprocess.h \
    miro/mirocommon.h \
    miro/mirodeploydialog.h \
    miro/mirodeployprocess.h \
    miro/miroprocess.h \
    modeldialog/descriptiondialog.h \
    modeldialog/glbparser.h \
    modeldialog/library.h \
    modeldialog/libraryitem.h \
    modeldialog/librarymodel.h \
    modeldialog/modeldialog.h \
    modeldialog/tableview.h \
    msgbox.h \
    navigator/navigatorcontent.h \
    navigator/navigatordialog.h \
    navigator/navigatorlineedit.h \
    navigator/navigatormodel.h \
    neos/httpmanager.h \
    neos/neosmanager.h \
    neos/neosprocess.h \
    neos/neosstartdialog.h \
    neos/xmlrpc.h \
    networkmanager.h \
    numerics/doubleFormat.h \
    numerics/doubleformatter.h \
    option/commandline.h \
    option/configoptiondefinitionmodel.h \
    option/definitionitemdelegate.h \
    option/envvarcfgcompleterdelegate.h \
    option/envvarconfigeditor.h \
    option/envvartablemodel.h \
    option/gamsconfigeditor.h \
    option/gamsoptiondefinitionmodel.h \
    option/gamsuserconfig.h \
    option/lineeditcompleteevent.h \
    option/option.h \
    option/optiondefinitionitem.h \
    option/optiondefinitionmodel.h \
    option/optionsortfilterproxymodel.h \
    option/optiontokenizer.h \
    option/optiontablemodel.h \
    option/solveroptiontablemodel.h \
    option/gamsparamtablemodel.h \
    option/configparamtablemodel.h \
    option/solveroptiondefinitionmodel.h \
    option/optionitemdelegate.h \
    option/optionwidget.h \
    option/configparameditor.h \
    option/gamsparameditor.h \
    option/solveroptioneditor.h \
    option/gamsparameterwidget.h \
    palettestylemanager.h \
    pinviewwidget.h \
    process/abstractprocess.h \
    process/connectprocess.h \
    process/gamsaboutprocess.h \
    process/gamsgetkeyprocess.h \
    process/gamslibprocess.h \
    process/gamsprobeprocess.h \
    process/gamsprocess.h \
    process/gmsunzipprocess.h \
    process/gmszipprocess.h \
    reference/filereferenceitem.h \
    reference/filereferencewidget.h \
    reference/fileusedfilterproxymodel.h \
    reference/fileusedtreemodel.h \
    reference/reference.h \
    reference/referencedatatype.h \
    reference/referenceitemmodel.h \
    reference/referencetabstyle.h \
    reference/referencetreemodel.h \
    reference/referenceviewer.h \
    reference/sortedfileheaderview.h \
    reference/symboldatatype.h \
    reference/symbolreferenceitem.h \
    reference/symbolreferencewidget.h \
    reference/symboltablemodel.h \
    search/abstractsearchfilehandler.h \
    search/fileworker.h \
    search/findadapter.h \
    search/findwidget.h \
    search/findworker.h \
    search/result.h \
    search/resultitem.h \
    search/resultsview.h \
    search/resulttreeview.h \
    search/search.h \
    search/searchcommon.h \
    search/searchdialog.h \
    search/searchfile.h \
    search/searchfilehandler.h \
    search/searchlocator.h \
    search/searchresultmodel.h \
    search/searchresultviewitemdelegate.h \
    search/searchworker.h \
    settings.h \
    settingsdialog.h \
    statuswidgets.h \
    support/checkforupdate.h \
    support/distributionvalidator.h \
    support/gamslicenseinfo.h       \
    support/gamslicensingdialog.h \
    support/licensebutton.h \
    support/licensefetcher.h \
    support/solverconfiginfo.h      \
    support/updatewidget.h \
    support/versioninfoloader.h \
    svgengine.h \
    syntax.h \
    syntax/blockcode.h \
    syntax/blockdata.h \
    syntax/htmlconverter.h \
    syntax/syntaxcommon.h \
    syntax/syntaxdeclaration.h \
    syntax/syntaxengine.h \
    syntax/syntaxformats.h \
    syntax/syntaxhighlighter.h \
    syntax/syntaxidentifier.h \
    syntax/syntaxworker.h \
    syntax/systemloghighlighter.h \
    syntax/textmark.h \
    syntax/textmarkrepo.h \
    tabbarstyle.h \
    tabdialog.h \
    tabwidget.h \
    theme.h \
    themewidget.h \
    tooltipproxystyle.h \
    version.h \
    viewhelper.h \
    welcome/welcomepage.h \
    welcome/wplabel.h

FORMS += \
    confirmdialog.ui \
    connect/connecteditor.ui \
    encodingsdialog.ui \
    engine/efieditor.ui \
    engine/enginestartdialog.ui \
    file/gprimporter.ui \
    file/pathselect.ui \
    file/projectedit.ui \
    filesystemwidget.ui \
    gamscom/debugwidget.ui \
    gdxdiffdialog/gdxdiffdialog.ui \
    gdxviewer/exportdialog.ui \
    gdxviewer/gdxsymbolview.ui \
    gdxviewer/gdxviewer.ui \
    gdxviewer/labelfilterdialog.ui \
    gdxviewer/valuefilterdialog.ui \
    lxiviewer/lxiviewer.ui \
    mainwindow.ui \
    miro/mirodeploydialog.ui \
    modeldialog/descriptiondialog.ui \
    modeldialog/modeldialog.ui \
    navigator/navigatordialog.ui \
    neos/neosstartdialog.ui \
    option/envvarconfigeditor.ui \
    option/gamsconfigeditor.ui \
    option/gamsparameterwidget.ui \
    option/optionwidget.ui \
    pinviewwidget.ui \
    reference/filereferencewidget.ui \
    reference/referenceviewer.ui \
    reference/symbolreferencewidget.ui \
    search/findwidget.ui \
    search/resultsview.ui \
    search/searchdialog.ui \
    settingsdialog.ui \
    support/gamslicensingdialog.ui \
    support/updatewidget.ui \
    tabdialog.ui \
    themewidget.ui \
    welcome/welcomepage.ui

RESOURCES += \
    ../fonts/fonts.qrc \
    ../icons/icons.qrc

DISTFILES += \
    ../platform/windows/studio.rc

equals(QWEBENGINE, "true") {
DEFINES += QWEBENGINE
QT      += webenginewidgets
SOURCES += help/bookmarkdialog.cpp \
    help/helppage.cpp \
    help/helptoolbar.cpp \
    help/helpview.cpp \
    help/helpwidget.cpp \
    welcome/overview.cpp

HEADERS += help/bookmarkdialog.h \
    help/helpdata.h \
    help/helppage.h \
    help/helptoolbar.h \
    help/helpview.h \
    help/helpwidget.h \
    welcome/overview.h

FORMS += help/bookmarkdialog.ui \
    help/helpwidget.ui
} else {
    message("Building Studio without QWebEngine support.")
}

OTHER_FILES +=                                      \
    ../platform/macos/studio.entitlements.plist     \
    ../platform/macos/webengine.entitlements.plist  \
    ../platform/linux/gamsstudio.desktop            \
    ../ci/cloudfront-deploy.sh                      \
    ../ci/github-deploy.sh                          \
    ../ci/codechecker.sh                            \
    ../ci/qt-deploy.sh                              \
    ../ci/skipfile.txt                              \
    ../ci/.gitlab-ci-0-gams.yml                     \
    ../ci/.gitlab-ci-1-build.yml                    \
    ../ci/.gitlab-ci-2-test.yml                     \
    ../ci/.gitlab-ci-3-pack.yml                     \
    ../ci/.gitlab-ci-4-deploy.yml                   \
    ../ci/.gitlab-ci-5-analyze.yml                  \
    ../.gitlab-ci.yml                               \
    ../CHANGELOG                                    \
    ../README.md                                    \
    ../version
