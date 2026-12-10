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
#ifndef TESTMEMORYMAPPER_H
#define TESTMEMORYMAPPER_H

#include "editors/memorymapper.h"
#include <QTest>

using gams::studio::MemoryMapper;

///
/// These tests only use the public interface of the MemoryMapper. They describe the expected behavior of the
/// process log, independent of the internal storage structure.
///
class TestMemoryMapper : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    // line assembly
    void testLineSplitting();
    void testOpenLineContinued();
    void testCarriageReturnOverwrites();
    void testAppendLinesSignal();
    void testRunEndsWithEmptyLine();

    // runs
    void testOldRunsAreGrayed();
    void testKeptRunCount();
    void testReset();

    // remote output
    void testRemoteLinesMarked();

    // limiting the size of a run
    void testShrinkKeepsHeadAndTail();
    void testShrinkWithLongRun();

    // links and errors
    void testErrorMarks();
    void testErrorText();
    void testRegisterGeneratedFile();
    void testFirstErrorLine();
    void testFirstErrorLineAfterShrink();
    void testFindClosestLst();

    // solver output
    void testSolverSection();
    void testHideSolverOutput();
    void testToggleSection();
    void testRunningSection();
    void testSearchInHiddenSection();
    void testSectionWithOmittedLines();

    // navigation
    void testScrolling();
    void testSelection();
    void testSearch();

private:
    void startRun(int runBudget = 0);
    void feed(const QByteArray &data);
    void feedLines(int from, int to, const QByteArray &suffix = " ########");
    bool find(const QRegularExpression &regex, QTextDocument::FindFlags flags = QTextDocument::FindFlags());
    QStringList contentLines(QList<gams::studio::LineFormat> *formats = nullptr);

    MemoryMapper *mMapper = nullptr;
};

#endif // TESTMEMORYMAPPER_H
