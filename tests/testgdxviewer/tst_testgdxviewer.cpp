/**
 * GAMS Studio
 *
 * Copyright (c) 2017-2026 GAMS Software GmbH <support@gams.com>
 * Copyright (c) 2017-2026 GAMS Development Corp. <support@gams.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */
#include <QTest>
#include <QTimer>
#include <QMainWindow>
#include <QTextEdit>
#include <QTableView>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>
#include <QSignalSpy>
#include <QProcess>
#include <QFileInfo>
#include <QStandardPaths>
#include <memory>
#include <commonpaths.h>

// add necessary includes here
#include <settings.h>
#include <dockwidget.h>
#include <gdxviewer/gdxviewer.h>
#include <gdxviewer/gdxsymbol.h>
#include <gdxviewer/gdxsymboltablemodel.h>
#include <gdxviewer/gdxsymbolview.h>
#include <gdxviewer/gdxviewerstate.h>
#include <gdxviewer/gdxsymbolviewstate.h>
#include <gdxviewer/chartdialog.h>

using namespace gams::studio;
using namespace gams::studio::gdxviewer;

class TestGdxViewer : public QObject
{
    Q_OBJECT

public:
    TestGdxViewer();
    ~TestGdxViewer();

private slots:
    void initTestCase();
    void cleanupTestCase();
    void test_createGdxViewer();
    void test_export();
    void test_chartState();
    void test_chartHints();
    void test_releaseWithCharts();
    void test_releaseWithChartMenu();
    void test_restoreCharts();
    void test_dockFullScreenEsc();

private:
    bool runProcess(const QString &program, const QStringList &args, const QString &workDir);
    bool createGdxFile(const QString &model);
    QString workFile(const QString &fileName) const;
    GdxViewer *openViewer(QMainWindow &main);
    ChartDialog *openChart(GdxViewer *viewer, const QString &symbol);

    // CI runners can be slow: starting GMSPython and loading the Connect agents (pandas, openpyxl)
    // alone may take well above 20s on a loaded machine
    static const int ProcessTimeout = 60000;
    static const int ExportTimeout = 180000;
};

TestGdxViewer::TestGdxViewer()
{

}

TestGdxViewer::~TestGdxViewer()
{

}

void TestGdxViewer::initTestCase()
{
    CommonPaths::setSystemDir();
    Settings::createSettings(true, false, false);
}

void TestGdxViewer::cleanupTestCase()
{

}

QString TestGdxViewer::workFile(const QString &fileName) const
{
    return QDir::toNativeSeparators(QDir(CommonPaths::defaultWorkingDir(true)).absoluteFilePath(fileName));
}

bool TestGdxViewer::runProcess(const QString &program, const QStringList &args, const QString &workDir)
{
    QProcess proc;
    proc.setProgram(QDir::toNativeSeparators(QDir(CommonPaths::systemDir()).absoluteFilePath(program)));
    proc.setArguments(args);
    proc.setWorkingDirectory(workDir);
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start();
    if (!proc.waitForStarted()) {
        qWarning() << "Failed to start" << proc.program() << ":" << proc.errorString();
        return false;
    }
    if (!proc.waitForFinished(ProcessTimeout)) {
        qWarning() << "Timeout running" << proc.program() << args;
        proc.kill();
        proc.waitForFinished();
        return false;
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        qWarning() << proc.program() << args << "failed with exit code" << proc.exitCode()
                   << "\n" << proc.readAll().constData();
        return false;
    }
    return true;
}

bool TestGdxViewer::createGdxFile(const QString &model)
{
    const QString workDir = QDir::toNativeSeparators(CommonPaths::defaultWorkingDir(true));
    QFile::remove(workFile(model + ".gdx"));
    if (!runProcess("gamslib", { model, workDir }, workDir))
        return false;
    if (!runProcess("gams", { model + ".gms", "gdx", model + ".gdx" }, workDir))
        return false;
    return QFileInfo::exists(workFile(model + ".gdx"));
}

void TestGdxViewer::test_createGdxViewer()
{
    QVERIFY2(createGdxFile("trnsport"), "Failed to create trnsport.gdx");

    // create GdxViewer instance
    GdxViewer *gdxViewer = new GdxViewer(workFile("trnsport.gdx"), CommonPaths::systemDir(), "utf-8");
    delete gdxViewer;
    gdxViewer = nullptr;
}

void TestGdxViewer::test_chartState()
{
    QMainWindow main;
    QTableView table;
    ChartDialog chart("test.gdx|x", &table, 2, &main);
    QVariantMap state {{"open", true}, {"floating", true}, {"onTop", true}, {"area", int(Qt::BottomDockWidgetArea)},
                       {"dockSize", QVariantList {500, 300}}, {"floatRect", QVariantList {50, 60, 800, 500}},
                       {"type", "pie"}, {"swap", true}, {"horizontal", true}, {"curve", 0}};
    QVERIFY(ChartDialog::isOpen(state));
    QVERIFY(!ChartDialog::isOpen(QVariantMap()));

    // the state of the symbol keeps the state of the chart
    GdxSymbolViewState symbolState;
    symbolState.setChartState(state);
    QVariantMap map;
    symbolState.write(map);
    GdxSymbolViewState restoredState;
    restoredState.read(map);
    QCOMPARE(restoredState.chartState(), state);

    chart.restoreState(restoredState.chartState());
    chart.close();      // an open chart returns the given state until it has been shown
    const QVariantMap saved = chart.saveState();
    QCOMPARE(saved.value("open").toBool(), false);
    for (const QString &key : {"floating", "onTop", "area", "type", "swap", "horizontal", "curve"})
        QCOMPARE(saved.value(key), state.value(key));

    // invalid and missing values are tolerated
    chart.restoreState({{"open", true}, {"area", 77}, {"type", "unknown"}, {"floatRect", "x"},
                        {"view", QVariantMap {{"zoom2D", QVariantList {1, 0, 5, "x"}}, {"view3D", 3}}}});
    chart.close();
    QCOMPARE(chart.saveState().value("type").toString(), QString("pie"));
    QCOMPARE(chart.saveState().value("area").toInt(), int(Qt::BottomDockWidgetArea));
}

GdxViewer *TestGdxViewer::openViewer(QMainWindow &main)
{
    GdxViewer *viewer = new GdxViewer(workFile("trnsport.gdx"), CommonPaths::systemDir(), "utf-8");
    main.setCentralWidget(viewer);
    main.resize(900, 600);
    main.show();
    return viewer;
}

ChartDialog *TestGdxViewer::openChart(GdxViewer *viewer, const QString &symbol)
{
    QTableView *symbols = viewer->findChild<QTableView*>("tvSymbols");
    for (int row = 0; row < symbols->model()->rowCount(); ++row) {
        if (symbols->model()->index(row, 1).data().toString() == symbol)
            symbols->selectRow(row);
    }
    GdxSymbol *sym = viewer->gdxSymbolTable()->getSymbolByName(symbol);
    GdxSymbolView *view = viewer->symbolViewByName(symbol);
    if (!view || !QTest::qWaitFor([&]() { return sym->isLoaded() && view->stateInitialized(); }))
        return nullptr;
    if (!view->isTableViewActive())
        view->findChild<QPushButton*>("pbToggleView")->click();
    view->findChild<QPushButton*>("pbChart")->click();
    return ChartDialog::find(viewer->gdxFile() + '|' + symbol);
}

void TestGdxViewer::test_chartHints()
{
    QMainWindow main;
    QTableView table;
    ChartDialog chart("test.gdx|hints", &table, 2, &main);
    chart.setFloating(true);
    chart.show();
    // without a desktop session (e.g. a CI service) windows aren't shown
    if (!QTest::qWaitForWindowExposed(&chart))
        QSKIP("The window isn't exposed");
    // the hints close when the window is deactivated: a late activation by the window manager would close them
    // (qWaitForWindowActive accepts a tool window as soon as its parent is active)
    chart.activateWindow();
    if (!QTest::qWaitFor([&chart]() { return QApplication::activeWindow() == &chart; }))
        QSKIP("The window manager doesn't activate the window");
    QToolButton *button = nullptr;
    const auto buttons = chart.findChildren<QToolButton*>();
    for (QToolButton *b : buttons)
        if (b->text() == "?") button = b;
    QVERIFY(button);
    // the events are sent to the window, like real ones, which passes them on to the button
    const QPoint pos = button->mapTo(&chart, button->rect().center());
    QTest::mouseClick(chart.windowHandle(), Qt::LeftButton, Qt::NoModifier, pos);
    QVERIFY(button->isChecked());
    QTest::mouseClick(chart.windowHandle(), Qt::LeftButton, Qt::NoModifier, pos);
    QVERIFY(!button->isChecked());
}

void TestGdxViewer::test_releaseWithCharts()
{
    QVERIFY2(createGdxFile("trnsport"), "Failed to create trnsport.gdx");
    QMainWindow main;
    GdxViewer *viewer = openViewer(main);
    QVERIFY(openChart(viewer, "a"));
    QVERIFY(openChart(viewer, "d"));
    QCOMPARE(ChartDialog::openCount(), 2);
    // deleting the view of one chart notifies the views of the others
    viewer->releaseFile();
    QCOMPARE(ChartDialog::openCount(), 0);
    delete viewer;
}

void TestGdxViewer::test_releaseWithChartMenu()
{
    QVERIFY2(createGdxFile("trnsport"), "Failed to create trnsport.gdx");
    QMainWindow main;
    GdxViewer *viewer = openViewer(main);
    ChartDialog *chart = openChart(viewer, "d");
    QVERIFY(chart);
    ChartWidget *widget = chart->findChild<ChartWidget*>();
    QVERIFY(widget);
    bool menuOpen = false;
    QTimer::singleShot(200, viewer, [&]() {
        menuOpen = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        viewer->releaseFile();
    });
    QContextMenuEvent event(QContextMenuEvent::Mouse, QPoint(10, 10), widget->mapToGlobal(QPoint(10, 10)));
    QApplication::sendEvent(widget, &event);
    QVERIFY(menuOpen);
    QCOMPARE(ChartDialog::openCount(), 0);
    delete viewer;
}

void TestGdxViewer::test_restoreCharts()
{
    QVERIFY2(createGdxFile("trnsport"), "Failed to create trnsport.gdx");
    QVariantMap state;
    {
        QMainWindow main;
        GdxViewer *viewer = openViewer(main);
        QVERIFY(openChart(viewer, "a"));
        QVERIFY(openChart(viewer, "d"));
        viewer->releaseFile();      // saves the state
        viewer->state()->write(state);
        delete viewer;
    }
    QMainWindow main;
    GdxViewer *viewer = openViewer(main);
    viewer->readState(state);
    // the selected symbols change before the charts are opened: the view of a deselected one has no parent
    QTableView *symbols = viewer->findChild<QTableView*>("tvSymbols");
    for (int row = 1; row < symbols->model()->rowCount(); ++row)
        symbols->selectRow(row);
    QTRY_COMPARE(ChartDialog::openCount(), 2);
    for (const QString &symbol : {"a", "d"}) {
        ChartDialog *chart = ChartDialog::find(viewer->gdxFile() + '|' + symbol);
        QVERIFY(chart);
        QCOMPARE(chart->parentWidget(), &main);
    }
    delete viewer;
    QCOMPARE(ChartDialog::openCount(), 0);
}

void TestGdxViewer::test_export()
{
    QVERIFY2(createGdxFile("trnsport"), "Failed to create trnsport.gdx");
    // ConnectProcess silently does nothing if GMSPython is missing, which would end in a timeout
    QVERIFY2(!QStandardPaths::findExecutable("GMSPython/python", { CommonPaths::systemDir() }).isEmpty(),
             "GMSPython not found in GAMS system directory");

    const QString connectFile = workFile("trnsport_export.yaml");
    const QString excelFile = workFile("trnsport_export.xlsx");
    QFile::remove(connectFile);
    QFile::remove(excelFile);

    // declaration order ensures destruction in reverse order: driver -> model -> viewer
    std::unique_ptr<GdxViewer> gdxViewer(new GdxViewer(workFile("trnsport.gdx"), CommonPaths::systemDir(), "utf-8"));
    std::unique_ptr<ExportModel> exportModel(new ExportModel(gdxViewer->gdxSymbolTable()));
    exportModel->selectAll();
    std::unique_ptr<ExportDriver> exportDriver(new ExportDriver(gdxViewer.get(), exportModel.get()));

    // connect before starting so a fast finish can't be missed
    QSignalSpy doneSpy(exportDriver.get(), &ExportDriver::exportDone);
    QVERIFY(doneSpy.isValid());

    exportDriver->saveAndExecute(connectFile, excelFile,
                                 QDir::toNativeSeparators(CommonPaths::defaultWorkingDir(true)),
                                 true,
                                 true,
                                 "EPS",
                                 "INF",
                                 "-INF",
                                 "UNDEF",
                                 "NA");
    QVERIFY2(QFileInfo::exists(connectFile), "Connect instruction file was not written");

    if (doneSpy.isEmpty() && !doneSpy.wait(ExportTimeout)) {
        exportDriver->cancelProcess(5000);
        QFAIL(qPrintable(QString("Timeout in test_export: export did not finish within %1s").arg(ExportTimeout / 1000)));
    }
    QVERIFY2(QFileInfo::exists(excelFile), "Export finished but no Excel file was written");
}

void TestGdxViewer::test_dockFullScreenEsc()
{
    // Esc leaves the full screen view of a floating dock widget, as the title bar may not be reachable
    QMainWindow main;
    main.setCentralWidget(new QTextEdit);
    main.resize(800, 600);
    DockWidget *dock = new DockWidget("dock", &main);
    dock->setObjectName("dock");
    dock->setWidget(new QTextEdit);
    main.addDockWidget(Qt::RightDockWidgetArea, dock);
    main.show();
    // without a desktop session (e.g. a CI service) windows aren't shown
    if (!QTest::qWaitForWindowExposed(&main))
        QSKIP("The window isn't exposed");
    dock->setFloating(true);
    dock->setGeometry(200, 200, 400, 300);
    QTest::qWait(200);
    const QRect normal = dock->geometry();
    dock->setFullScreenView(true);
    QVERIFY(dock->isFullScreenView());
    // Esc is a shortcut of the window: it only works in the active window, which the window manager may activate late
    // (qWaitForWindowActive accepts a tool window as soon as its parent is active)
    if (!QTest::qWaitFor([dock]() { return QApplication::activeWindow() == dock; }))
        QSKIP("The window manager doesn't activate the window");
    QTest::keyClick(dock, Qt::Key_Escape);
    QVERIFY(!dock->isFullScreenView());
    // the window manager may apply the geometry later
    QTRY_COMPARE(dock->geometry(), normal);
}

QTEST_MAIN(TestGdxViewer)

#include "tst_testgdxviewer.moc"
