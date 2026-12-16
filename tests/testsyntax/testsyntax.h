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
#ifndef TESTSYNTAX_H
#define TESTSYNTAX_H

#include <QTest>

class TestSyntax : public QObject
{
    Q_OBJECT

private slots:
    // SyntaxEngine: pure parsing, no thread, no document
    void testEngine_commentLine();
    void testEngine_commentBlockState();
    void testEngine_maxLineLength();
    void testEngine_kindAt();
    void testEngine_noSemicolon_data();
    void testEngine_noSemicolon();
    void testEngine_placeholder_data();
    void testEngine_placeholder();
    void testEngine_keywordDoc_data();
    void testEngine_keywordDoc();

    // SyntaxWorker: called directly, without a thread
    void testWorker_setText();
    void testWorker_editPropagates();
    void testWorker_propagationStops();
    void testWorker_maxLines();
    void testWorker_syntaxOfLine();

    // SyntaxHighlighter: worker in the syntax thread, connected to a QTextDocument
    void testHighlighter_initial();
    void testHighlighter_edit();
    void testHighlighter_formatsApplied();
    void testHighlighter_syncQueryAfterEdit();
    void testHighlighter_pauseResume();
    void testHighlighter_randomEdits();
};

#endif // TESTSYNTAX_H
