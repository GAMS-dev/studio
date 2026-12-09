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
#include <QSignalSpy>
#include <QProcess>
#include <QFileInfo>
#include <QStandardPaths>
#include <memory>
#include <commonpaths.h>

// add necessary includes here
#include <settings.h>
#include <gdxviewer/gdxviewer.h>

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

private:
    bool runProcess(const QString &program, const QStringList &args, const QString &workDir);
    bool createGdxFile(const QString &model);
    QString workFile(const QString &fileName) const;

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

QTEST_MAIN(TestGdxViewer)

#include "tst_testgdxviewer.moc"
