/*
 * This file is part of the GAMS Studio project.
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
#include "testmemorymapper.h"
#include "editors/logparser.h"

#include <QSignalSpy>
#include <QRegularExpression>

using namespace gams::studio;

namespace {

const QColor COldRunColor(125, 125, 125);
const int CKeptRuns = 5;

// A compilation with errors, as written by GAMS with "lo=3 ide=1"
const QByteArray CErrorLog(
    "--- Starting compilation\n"
    "--- err.gms(3) 3 Mb 3 Errors[FIL:\"/work/err.gms\",3,0]\n"
    "*** Error 120 in /work/err.gms[ERR:\"/work/err.gms\",3,3][LST:8]\n"
    "    Unknown identifier entered as set\n"
    "*** Error 340 in /work/err.gms[ERR:\"/work/err.gms\",3,3][LST:8]\n"
    "    A label/element with the same name exist. You may have forgotten\n"
    "       to quote a label/element reference.\n"
    "*** Error 171 in /work/err.gms[ERR:\"/work/err.gms\",3,4][LST:8]\n"
    "    Domain violation for set\n"
    "--- err.gms(4) 3 Mb 4 Errors[FIL:\"/work/err.gms\",4,0]\n"
    "*** Error 140 in /work/err.gms[ERR:\"/work/err.gms\",4,1][LST:15]\n"
    "    Unknown symbol\n"
    "*** Status: Compilation error(s)[LST:39]\n"
    "--- Job err.gms Stop 12/10/26 17:28:29 elapsed 0:00:00.002\n");

// A solve, as written by GAMS with "lo=3 ide=1"
const QByteArray CSolveLog(
    "--- Generating LP model transport[LST:73]\n"
    "---   6 rows  7 columns  19 non-zeroes\n"
    "--- Executing CPLEX (Solvelink=2): elapsed 0:00:00.003[LST:143]\n"
    "\n"
    "IBM ILOG CPLEX   55.0.0 51383a43 Nov 18, 2026   (BETA) LEG x86 64bit/Linux\n"
    "\n"
    "*** This solver runs with a demo license. No commercial use.\n"
    "--- Starting Cplex\n"
    "Iteration      Dual Objective            In Variable           Out Variable\n"
    "     1              73.125000    x(seattle,new-york) demand(new-york) slack\n"
    "--- LP status (1): optimal.\n"
    "\n"
    "Optimal solution found\n"
    "Objective:          153.675000\n"
    "\n"
    "--- Reading solution for model transport[LST:155]\n"
    "--- Executing after solve: elapsed 0:00:00.015[LST:230]\n"
    "*** Status: Normal completion[LST:266]\n");
const int CSolverLines = 12;    // the lines between "--- Executing CPLEX" and "--- Reading solution"
const QString CExecLine("--- Executing CPLEX (Solvelink=2): elapsed 0:00:00.003");
const QString CReadLine("--- Reading solution for model transport");

QString fillLine(int nr, const QByteArray &suffix = " ########")
{
    return QString("line %1").arg(nr, 4, 10, QChar('0')) + suffix;
}

bool isOldRunFormat(const LineFormat &format)
{
    return format.format.foreground().color() == COldRunColor;
}

}

void TestMemoryMapper::init()
{
    qRegisterMetaType<gams::studio::LogParser::MarkData>();
    mMapper = new MemoryMapper();
    mMapper->setLogParser(new LogParser("UTF-8"));
    mMapper->setEncoding("UTF-8");
    mMapper->setVisibleLineCount(10);
}

void TestMemoryMapper::cleanup()
{
    delete mMapper;
    mMapper = nullptr;
}

void TestMemoryMapper::startRun(int runBudget)
{
    if (runBudget > 0)
        mMapper->setRunBudget(runBudget, runBudget);
    mMapper->startRun();
}

void TestMemoryMapper::feed(const QByteArray &data)
{
    mMapper->addProcessLog(data);
}

void TestMemoryMapper::feedLines(int from, int to, const QByteArray &suffix)
{
    for (int i = from; i < to; ++i)
        feed(fillLine(i, suffix).toLatin1() + '\n');
}

QStringList TestMemoryMapper::contentLines(QList<LineFormat> *formats)
{
    mMapper->setVisibleTopLine(0);
    QList<LineFormat> fmts;
    QStringList res = mMapper->lines(0, mMapper->lineCount(), fmts).split('\n');
    while (!res.isEmpty() && res.last().isEmpty())
        res.removeLast();
    if (formats) *formats = fmts.mid(0, res.size());
    return res;
}

bool TestMemoryMapper::find(const QRegularExpression &regex, QTextDocument::FindFlags flags)
{
    // the search is split into parts, the caller repeats it while continueFind is set
    bool continueFind = false;
    for (int i = 0; i < 1000; ++i) {
        if (mMapper->searchText(regex, flags, continueFind)) return true;
        if (!continueFind) return false;
    }
    return false;
}

// ------------------------------------------------------------------------------------------------ line assembly

void TestMemoryMapper::testLineSplitting()
{
    startRun();
    feed("a\nb\r\nc\n\nd\n");
    mMapper->endRun();
    QCOMPARE(contentLines(), QStringList({"a", "b", "c", "", "d"}));
    QCOMPARE(mMapper->lineCount(), 6); // the open (empty) last line is counted
}

void TestMemoryMapper::testOpenLineContinued()
{
    startRun();
    feed("a\nhal");
    feed("f a li");
    feed("ne\nb\n");
    QCOMPARE(contentLines(), QStringList({"a", "half a line", "b"}));

    // a line that hasn't been terminated is visible, too
    feed("--- Job queued (5 sec)");
    QCOMPARE(contentLines().last(), QString("--- Job queued (5 sec)"));
}

void TestMemoryMapper::testCarriageReturnOverwrites()
{
    startRun();
    feed("x\n10%\r20%\r");
    feed("30%\rdone\n");
    feed("y\r\nz\r\n");
    mMapper->endRun();
    QCOMPARE(contentLines(), QStringList({"x", "done", "y", "z"}));
}

void TestMemoryMapper::testAppendLinesSignal()
{
    // the lines for the log file: overwritten lines are skipped
    QSignalSpy spy(mMapper, &MemoryMapper::appendLines);
    startRun();
    feed("a\nb");
    feed("\nx\n10%\r20%\r30%\rdone\nc\r\n");
    mMapper->endRun();
    QStringList lines;
    for (const QList<QVariant> &args : std::as_const(spy))
        lines << args.at(0).toStringList();
    QCOMPARE(lines, QStringList({"a", "b", "x", "done", "c"}));
}

void TestMemoryMapper::testRunEndsWithEmptyLine()
{
    QSignalSpy spy(mMapper, &MemoryMapper::appendLines);
    startRun();
    feed("a\nb");
    mMapper->endRun();
    QCOMPARE(mMapper->lineCount(), 3);
    mMapper->setVisibleTopLine(0);
    QCOMPARE(mMapper->lines(0, 3), QString("a\nb\n"));

    // the unterminated last line is written to the log, too
    QStringList lines;
    for (const QList<QVariant> &args : std::as_const(spy))
        lines << args.at(0).toStringList();
    QCOMPARE(lines, QStringList({"a", "b"}));

    // output that ends with a line break gets no additional line
    startRun();
    feed("c\n");
    mMapper->endRun();
    QCOMPARE(mMapper->lineCount(), 5);
    QCOMPARE(mMapper->lines(0, 5), QString("a\nb\n\nc\n"));
}

// ------------------------------------------------------------------------------------------------ runs

void TestMemoryMapper::testOldRunsAreGrayed()
{
    startRun();
    feed("r1a\nr1b\n");
    mMapper->endRun();
    startRun();
    feed("r2a\n");

    QList<LineFormat> formats;
    QStringList lines = contentLines(&formats);
    QCOMPARE(lines, QStringList({"r1a", "r1b", "", "r2a"}));
    QVERIFY(isOldRunFormat(formats.at(0)));
    QVERIFY(isOldRunFormat(formats.at(1)));
    QVERIFY(!isOldRunFormat(formats.at(3)));
}

void TestMemoryMapper::testKeptRunCount()
{
    for (int run = 1; run <= CKeptRuns + 3; ++run) {
        startRun();
        feed(QByteArray("run") + QByteArray::number(run) + '\n');
        mMapper->endRun();
    }
    QStringList lines = contentLines();
    lines.removeAll("");
    QStringList expected;
    for (int run = 4; run <= CKeptRuns + 3; ++run)
        expected << QString("run%1").arg(run);
    QCOMPARE(lines, expected);
}

void TestMemoryMapper::testReset()
{
    startRun();
    feedLines(0, 20);
    mMapper->endRun();
    mMapper->reset();
    QVERIFY(mMapper->lineCount() <= 1);
    QVERIFY(contentLines().isEmpty());

    startRun();
    feed("again\n");
    mMapper->endRun();
    QStringList lines = contentLines();
    lines.removeAll("");
    QCOMPARE(lines, QStringList({"again"}));
}

// ------------------------------------------------------------------------------------------------ remote output

void TestMemoryMapper::testRemoteLinesMarked()
{
    // data packets starting with "[]" come from a remote process (e.g. GAMS Engine). Their lines are marked.
    startRun();
    feed("[]r1\nr2\n");
    feed("l1\n");
    feed("[]r3\n");
    mMapper->endRun();

    QList<LineFormat> formats;
    QStringList lines = contentLines(&formats);
    int i = lines.indexOf("r1");
    QVERIFY(i >= 0);
    QCOMPARE(lines.mid(i, 4), QStringList({"r1", "r2", "l1", "r3"}));
    QVERIFY(formats.at(i).lineMarked);
    QVERIFY(formats.at(i+1).lineMarked);
    QVERIFY(formats.at(i+3).lineMarked);
    QVERIFY(!formats.at(i+2).lineMarked);
}

// ------------------------------------------------------------------------------------------------ size limit

void TestMemoryMapper::testShrinkKeepsHeadAndTail()
{
    startRun(1024);
    feedLines(0, 600);
    mMapper->endRun();

    QStringList lines = contentLines();
    lines.removeAll("");
    QVERIFY(lines.size() < 600);
    QCOMPARE(lines.first(), fillLine(0));
    QCOMPARE(lines.last(), fillLine(599));

    // exactly one line marks the omitted part
    static const QRegularExpression rxOmitted("\\.\\.\\.|\\x{2026}");
    int omitted = -1;
    for (int i = 0; i < lines.size(); ++i) {
        if (rxOmitted.match(lines.at(i)).hasMatch()) {
            QCOMPARE(omitted, -1);
            omitted = i;
        }
    }
    QVERIFY(omitted > 0);

    // the head is complete from the start, the tail is complete up to the end
    for (int i = 0; i < omitted; ++i)
        QCOMPARE(lines.at(i), fillLine(i));
    int last = lines.size() - 1;
    int fragments = 0;
    for (int i = last; i > omitted; --i) {
        if (lines.at(i) != fillLine(599 - (last - i)))
            ++fragments;
    }
    QCOMPARE(fragments, 0);
}

void TestMemoryMapper::testShrinkWithLongRun()
{
    // data packets don't respect line ends
    startRun(1024);
    QByteArray data;
    for (int i = 0; i < 3000; ++i)
        data += fillLine(i).toLatin1() + '\n';
    for (int i = 0; i < data.size(); i += 37)
        feed(data.mid(i, 37));
    mMapper->endRun();

    QVERIFY(mMapper->size() < 4 * 1024);
    QVERIFY(mMapper->lineCount() < 300);
    QStringList lines = contentLines();
    QCOMPARE(lines.first(), fillLine(0));
    QCOMPARE(lines.last(), fillLine(2999));
    static const QRegularExpression rxLine("^line \\d{4} #{8}$");
    int other = 0;
    for (const QString &line : std::as_const(lines)) {
        if (!line.isEmpty() && !rxLine.match(line).hasMatch())
            ++other;
    }
    QCOMPARE(other, 1); // only the line that marks the omitted part
}

// ------------------------------------------------------------------------------------------------ links and errors

void TestMemoryMapper::testErrorMarks()
{
    QSignalSpy spy(mMapper, &MemoryMapper::createMarks);
    startRun();
    feed(CErrorLog);
    mMapper->endRun();

    QCOMPARE(spy.count(), 4);
    QList<int> errNrs;
    QList<int> lstLines;
    for (const QList<QVariant> &args : std::as_const(spy)) {
        LogParser::MarkData marks = args.at(0).value<LogParser::MarkData>();
        errNrs << marks.errNr;
        lstLines << marks.lstLine;
        QVERIFY(marks.errRef.contains("/work/err.gms"));
    }
    QCOMPARE(errNrs, QList<int>({120, 340, 171, 140}));
    QCOMPARE(lstLines, QList<int>({8, 8, 8, 15}));

    // the links are removed from the displayed text, the error lines get the error format
    QList<LineFormat> formats;
    QStringList lines = contentLines(&formats);
    int i = lines.indexOf("*** Error 120 in /work/err.gms");
    QVERIFY(i >= 0);
    QVERIFY(formats.at(i).format.isAnchor());
    QVERIFY(formats.at(i).extraLstFormat);
    QCOMPARE(formats.at(i).extraLstHRef, QString("LST:8"));
}

void TestMemoryMapper::testErrorText()
{
    QSignalSpy spy(mMapper->logParser(), &LogParser::setErrorText);
    startRun();
    feed(CErrorLog);
    mMapper->endRun();

    QMap<QString, int> texts;
    for (const QList<QVariant> &args : std::as_const(spy))
        texts.insert(args.at(1).toString(), args.at(0).toInt());
    QCOMPARE(texts.value("120\tUnknown identifier entered as set", -1), 8);
    QCOMPARE(texts.value("340\tA label/element with the same name exist. You may have forgotten\n"
                         "\tto quote a label/element reference.", -1), 8);
    QCOMPARE(texts.value("171\tDomain violation for set", -1), 8);
    QCOMPARE(texts.value("140\tUnknown symbol", -1), 15);
}

void TestMemoryMapper::testRegisterGeneratedFile()
{
    QSignalSpy spy(mMapper, &MemoryMapper::registerGeneratedFile);
    startRun();
    feed(CErrorLog);
    mMapper->endRun();
    QCOMPARE(spy.count(), 2);
    QCOMPARE(spy.at(0).at(0).toString(), QString("/work/err.gms"));
}

void TestMemoryMapper::testFirstErrorLine()
{
    startRun();
    feed("previous run\n");
    mMapper->endRun();
    QCOMPARE(mMapper->firstErrorLine(), -1);

    startRun();
    feed(CErrorLog);
    mMapper->endRun();
    QStringList lines = contentLines();
    QCOMPARE(mMapper->firstErrorLine(), lines.indexOf("*** Error 120 in /work/err.gms"));
}

void TestMemoryMapper::testFirstErrorLineAfterShrink()
{
    // the errors are in the kept tail of a shrunk run
    startRun(1024);
    feedLines(0, 300);
    feed(CErrorLog);
    feedLines(300, 305);
    mMapper->endRun();
    QStringList lines = contentLines();
    QVERIFY(lines.contains(fillLine(304)));
    QCOMPARE(mMapper->firstErrorLine(), lines.indexOf("*** Error 120 in /work/err.gms"));
}

void TestMemoryMapper::testFindClosestLst()
{
    startRun();
    feed("previous run [LST:3]\n");
    mMapper->endRun();
    startRun();
    feed(CErrorLog);
    mMapper->endRun();

    QStringList lines = contentLines();
    mMapper->setVisibleTopLine(0);
    QCOMPARE(mMapper->findClosestLst(lines.indexOf("    Unknown symbol")), QString("LST:15"));
    QCOMPARE(mMapper->findClosestLst(lines.indexOf("    Domain violation for set")), QString("LST:8"));
    // links of previous runs aren't used
    QCOMPARE(mMapper->findClosestLst(0), QString());
}

// ------------------------------------------------------------------------------------------------ solver output

void TestMemoryMapper::testSolverSection()
{
    startRun();
    feed(CSolveLog);
    mMapper->endRun();

    // the section is folded at the line that starts the solver
    QStringList lines = contentLines();
    int exec = lines.indexOf(CExecLine);
    QVERIFY(exec >= 0);
    QCOMPARE(lines.indexOf(CReadLine), exec + 1 + CSolverLines);
    MemoryMapper::FoldInfo fold = mMapper->foldAt(exec);
    QVERIFY(fold.isValid());
    QVERIFY(!fold.folded);
    QCOMPARE(fold.header, exec);
    QCOMPARE(fold.last, exec + CSolverLines);
    QCOMPARE(fold.lineCount, CSolverLines);
    QCOMPARE(fold.title, QString("CPLEX"));
    QVERIFY(!mMapper->foldAt(exec + 1).isValid());
    QVERIFY(!mMapper->foldAt(0).isValid());

    // all lines of the section belong to the header
    QCOMPARE(mMapper->foldHeaderOf(exec), exec);
    QCOMPARE(mMapper->foldHeaderOf(exec + 1), exec);
    QCOMPARE(mMapper->foldHeaderOf(exec + CSolverLines), exec);
    QCOMPARE(mMapper->foldHeaderOf(exec + CSolverLines + 1), -1);
    QCOMPARE(mMapper->foldHeaderOf(exec - 1), -1);
}

void TestMemoryMapper::testHideSolverOutput()
{
    startRun();
    feed(CSolveLog);
    mMapper->endRun();
    int allLines = mMapper->lineCount();

    mMapper->setHideSolverOutput(true);
    QStringList lines = contentLines();
    int exec = lines.indexOf(CExecLine);
    QCOMPARE(lines.at(exec + 1), CReadLine);
    QCOMPARE(mMapper->lineCount(), allLines - CSolverLines);
    MemoryMapper::FoldInfo fold = mMapper->foldAt(exec);
    QVERIFY(fold.folded);
    QCOMPARE(fold.last, exec);
    QCOMPARE(fold.lineCount, CSolverLines);

    // sections of the next run are hidden, too
    startRun();
    feed(CSolveLog);
    mMapper->endRun();
    QCOMPARE(mMapper->lineCount(), 2 * (allLines - CSolverLines));

    mMapper->setHideSolverOutput(false);
    QCOMPARE(mMapper->lineCount(), 2 * allLines);
}

void TestMemoryMapper::testToggleSection()
{
    startRun();
    feed(CSolveLog);
    feed(CSolveLog);
    mMapper->endRun();
    int allLines = mMapper->lineCount();

    // toggle the second section only
    QStringList lines = contentLines();
    int exec1 = lines.indexOf(CExecLine);
    int exec2 = lines.lastIndexOf(CExecLine);
    QVERIFY(exec2 > exec1);
    QVERIFY(mMapper->toggleFold(exec2));
    QCOMPARE(mMapper->lineCount(), allLines - CSolverLines);
    QVERIFY(mMapper->foldAt(exec2).folded);
    QVERIFY(!mMapper->foldAt(exec1).folded);
    lines = contentLines();
    QCOMPARE(lines.at(exec2 + 1), CReadLine);

    // collapse and expand all
    mMapper->collapseAll(true);
    QCOMPARE(mMapper->lineCount(), allLines - 2 * CSolverLines);
    QVERIFY(!mMapper->hideSolverOutput());  // the default for new sections is unchanged
    mMapper->collapseAll(false);
    QCOMPARE(mMapper->lineCount(), allLines);

    QVERIFY(!mMapper->toggleFold(exec1 + 1));   // not a header line
    QVERIFY(!mMapper->toggleFold(-1));
}

void TestMemoryMapper::testRunningSection()
{
    // while the solver runs, the folded section grows
    mMapper->setHideSolverOutput(true);
    startRun();
    QByteArray head = CSolveLog.left(CSolveLog.indexOf("--- Starting Cplex"));
    feed(head);
    QStringList lines = contentLines();
    QCOMPARE(lines.last(), CExecLine);
    QCOMPARE(mMapper->foldAt(lines.size() - 1).lineCount, 5);  // 4 lines plus the open line
    feed(CSolveLog.mid(head.size()));
    mMapper->endRun();
    lines = contentLines();
    int exec = lines.indexOf(CExecLine);
    QCOMPARE(mMapper->foldAt(exec).lineCount, CSolverLines);
    QCOMPARE(lines.at(exec + 1), CReadLine);
    QCOMPARE(lines.last(), QString("*** Status: Normal completion"));
}

void TestMemoryMapper::testSearchInHiddenSection()
{
    mMapper->setHideSolverOutput(true);
    startRun();
    feed(CSolveLog);
    mMapper->endRun();
    int hiddenLines = mMapper->lineCount();

    mMapper->setVisibleTopLine(0);
    mMapper->setPosToAbsStart();
    QVERIFY(find(QRegularExpression("Dual Objective")));
    QCOMPARE(mMapper->lineCount(), hiddenLines + CSolverLines);  // the section has been expanded
    QCOMPARE(mMapper->selectedText(), QString("Dual Objective"));
    QVERIFY(mMapper->positionLine().startsWith("Iteration"));

    // backwards from the end
    mMapper->collapseAll(true);
    mMapper->setPosToAbsEnd();
    QVERIFY(find(QRegularExpression("Optimal solution"), QTextDocument::FindBackward));
    QCOMPARE(mMapper->lineCount(), hiddenLines + CSolverLines);
    QCOMPARE(mMapper->positionLine(), QString("Optimal solution found"));
}

void TestMemoryMapper::testSectionWithOmittedLines()
{
    // the dropped lines of a run are inside the solver output
    startRun(1024);
    feed(CSolveLog.left(CSolveLog.indexOf("--- Starting Cplex")));
    feedLines(0, 300);
    feed(CSolveLog.mid(CSolveLog.indexOf("--- Starting Cplex")));
    mMapper->endRun();

    static const QRegularExpression rxOmitted("^\\.\\.\\. \\d+ lines omitted");
    QStringList lines = contentLines();
    int exec = lines.indexOf(CExecLine);
    QVERIFY(exec >= 0);
    QCOMPARE(lines.filter(rxOmitted).size(), 1);
    QCOMPARE(mMapper->foldAt(exec).last, lines.indexOf(CReadLine) - 1);

    // a hidden section includes the dropped lines
    mMapper->setHideSolverOutput(true);
    lines = contentLines();
    QCOMPARE(lines.filter(rxOmitted).size(), 0);
    QCOMPARE(lines.at(exec + 1), CReadLine);
    QCOMPARE(mMapper->foldAt(exec).lineCount, CSolverLines + 300);
}

// ------------------------------------------------------------------------------------------------ navigation

void TestMemoryMapper::testScrolling()
{
    startRun();
    feedLines(0, 50);
    mMapper->endRun();

    QVERIFY(mMapper->setVisibleTopLine(5));
    QCOMPARE(mMapper->visibleTopLine(), 5);
    QCOMPARE(mMapper->lines(0, 1), fillLine(5));
    mMapper->moveVisibleTopLine(3);
    QCOMPARE(mMapper->visibleTopLine(), 8);
    QCOMPARE(mMapper->lines(1, 1), fillLine(9));
    mMapper->moveVisibleTopLine(-100);
    QCOMPARE(mMapper->visibleTopLine(), 0);
    QVERIFY(!mMapper->atTail());

    // scrolling stops at the end of the scrollbar range of the TextView
    mMapper->moveVisibleTopLine(1000);
    QVERIFY(mMapper->atTail());
    QCOMPARE(mMapper->visibleTopLine(), mMapper->lineCount() - mMapper->reducedVisibleLineCount());
    QVERIFY(!mMapper->setVisibleTopLine(mMapper->visibleTopLine() + 1));
    QVERIFY(mMapper->visibleTopLine() > 30);
    QList<LineFormat> formats;
    QVERIFY(mMapper->lines(0, 12, formats).split('\n').contains(fillLine(49)));
}

void TestMemoryMapper::testSelection()
{
    startRun();
    feedLines(0, 20);
    mMapper->endRun();

    mMapper->setVisibleTopLine(0);
    mMapper->setPosRelative(2, 0);
    QVERIFY(!mMapper->hasSelection());
    mMapper->setPosRelative(4, 3, QTextCursor::KeepAnchor);
    QVERIFY(mMapper->hasSelection());
    QCOMPARE(mMapper->anchor(), QPoint(0, 2));
    QCOMPARE(mMapper->position(), QPoint(3, 4));
    QCOMPARE(mMapper->selectedText(), fillLine(2) + '\n' + fillLine(3) + '\n' + "lin");

    // the position is kept while scrolling
    mMapper->setVisibleTopLine(3);
    QCOMPARE(mMapper->position(), QPoint(3, 4));
    QCOMPARE(mMapper->position(true), QPoint(3, 1));
}

void TestMemoryMapper::testSearch()
{
    startRun();
    feedLines(0, 50);
    mMapper->endRun();

    mMapper->setVisibleTopLine(0);
    mMapper->setPosToAbsStart();
    QVERIFY(find(QRegularExpression("line 0017")));
    QCOMPARE(mMapper->position().y(), 17);
    QCOMPARE(mMapper->selectedText(), QString("line 0017"));

    QVERIFY(find(QRegularExpression("line 0004"), QTextDocument::FindBackward));
    QCOMPARE(mMapper->position().y(), 4);
    QVERIFY(!find(QRegularExpression("not there")));
}

QTEST_MAIN(TestMemoryMapper)
