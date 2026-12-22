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
#include "testsyntax.h"
#include "syntax/syntaxengine.h"
#include "syntax/syntaxworker.h"
#include "syntax/syntaxhighlighter.h"

#include <QSignalSpy>
#include <QTextDocument>
#include <QTextCursor>
#include <QTextLayout>
#include <QPlainTextDocumentLayout>
#include <QRandomGenerator>

using namespace gams::studio;
using namespace gams::studio::syntax;

namespace {

const QStringList cModel {
    "* a comment line",
    "Set i 'cities' / a, b /;",
    "$onText",
    "inside of a comment block",
    "$offText",
    "Parameter p(i);",
    "p(i) = 1;",
};

/// Highlights the lines sequentially with a fresh engine: the reference result
QList<LineSyntax> referenceSyntax(const QStringList &lines)
{
    SyntaxEngine engine;
    QList<LineSyntax> res;
    CodeRelationIndex code = 0;
    for (const QString &line : lines) {
        LineSyntax syntax;
        code = engine.highlightLine(line, code, syntax);
        res << syntax;
    }
    return res;
}

bool hasKind(const LineSyntax &syntax, SyntaxKind kind)
{
    for (const SyntaxRange &range : syntax.ranges)
        if (range.kind == kind) return true;
    return false;
}

/// Collects the results of a worker by line
class WorkerResults : public QObject
{
public:
    QHash<int, LineSyntaxPtr> lines;
    int emitted = 0;
    explicit WorkerResults(SyntaxWorker *worker) {
        connect(worker, &SyntaxWorker::linesHighlighted, this,
                [this](int, int fromLine, const QList<LineSyntaxPtr> &syntax) {
            for (int i = 0; i < syntax.size(); ++i)
                lines.insert(fromLine + i, syntax.at(i));
            emitted += int(syntax.size());
        });
    }
};

bool waitIdle(SyntaxWorker &worker)
{
    QSignalSpy spy(&worker, &SyntaxWorker::idle);
    return worker.isIdle() || spy.wait(5000);
}

bool waitIdle(SyntaxHighlighter &hl)
{
    QSignalSpy spy(&hl, &SyntaxHighlighter::idle);
    return hl.isIdle() || spy.wait(5000);
}

QTextDocument *createDocument(const QStringList &lines, QObject *parent)
{
    QTextDocument *doc = new QTextDocument(parent);
    doc->setDocumentLayout(new QPlainTextDocumentLayout(doc));
    doc->setPlainText(lines.join('\n'));
    return doc;
}

QStringList documentLines(QTextDocument *doc)
{
    QStringList res;
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next())
        res << block.text();
    return res;
}

} // namespace

// ----------------------------------------------------------------------------------------------------------
// SyntaxEngine
// ----------------------------------------------------------------------------------------------------------

void TestSyntax::testEngine_commentLine()
{
    SyntaxEngine engine;
    LineSyntax syntax;
    CodeRelationIndex code = engine.highlightLine("* a comment", 0, syntax);
    QCOMPARE(syntax.state, LineSyntax::Highlighted);
    QCOMPARE(code, 0);
    QCOMPARE(syntax.ranges.size(), 1);
    QCOMPARE(syntax.ranges.first().kind, SyntaxKind::CommentLine);
    QCOMPARE(syntax.ranges.first().start, 0);
    QCOMPARE(syntax.ranges.first().length, 11);
}

void TestSyntax::testEngine_commentBlockState()
{
    QList<LineSyntax> syntax = referenceSyntax(cModel);
    QVERIFY(hasKind(syntax.at(3), SyntaxKind::CommentBlock));
    QVERIFY(!hasKind(syntax.at(5), SyntaxKind::CommentBlock));
    QVERIFY(!hasKind(syntax.at(1), SyntaxKind::CommentBlock));
}

void TestSyntax::testEngine_maxLineLength()
{
    SyntaxEngine engine;
    LineSyntax syntax;
    engine.highlightLine("* a comment", 0, syntax, 5);
    QCOMPARE(syntax.state, LineSyntax::TooLong);
    QVERIFY(syntax.ranges.isEmpty());
}

void TestSyntax::testEngine_kindAt()
{
    SyntaxEngine engine;
    LineSyntax syntax;
    engine.highlightLine("* a comment", 0, syntax);
    QCOMPARE(syntax.kindAt(3), int(SyntaxKind::CommentLine));
    QVERIFY(!syntax.blockSyntax.isEmpty());
    QCOMPARE(syntax.blockSyntaxMap().first().first, int(SyntaxKind::Standard));

    // the DCO provides a documentation
    engine.highlightLine("$onText", 0, syntax);
    QCOMPARE(syntax.kindAt(1), int(SyntaxKind::Dco));
    QStringList doc = syntax.docAt(2);
    QCOMPARE(doc.size(), 2);
    QCOMPARE(doc.first().toLower(), QString("$ontext"));
}

void TestSyntax::testEngine_noSemicolon_data()
{
    QTest::addColumn<QStringList>("lines");
    QTest::addColumn<int>("line");
    QTest::addColumn<int>("pos");
    QTest::addColumn<SyntaxKind>("kind");

    QTest::newRow("declaration after assignment")
            << QStringList {"Set i / a, b /", "Parameter p(i);"} << 1 << 0 << SyntaxKind::Declaration;
    QTest::newRow("declaration in same line")
            << QStringList {"Set j / a / Parameter q;"} << 0 << 12 << SyntaxKind::Declaration;
    QTest::newRow("declaration after identifier")
            << QStringList {"Parameter q", "Variable z;"} << 1 << 0 << SyntaxKind::Declaration;
    QTest::newRow("declaration after description")
            << QStringList {"Scalar s 'text'", "Variable z;"} << 1 << 0 << SyntaxKind::Declaration;
    QTest::newRow("variable type after dimension")
            << QStringList {"Parameter p(i)", "Positive Variable x;"} << 1 << 0 << SyntaxKind::DeclarationVariableType;
    QTest::newRow("solve after model")
            << QStringList {"Model m / all /", "solve m using lp min x;"} << 1 << 0 << SyntaxKind::Solve;
    QTest::newRow("reserved after declaration")
            << QStringList {"Variable x", "display x.l;"} << 1 << 0 << SyntaxKind::Reserved;
    QTest::newRow("option after declaration")
            << QStringList {"Scalar s / 1 /", "option limrow = 0;"} << 1 << 0 << SyntaxKind::Option;
    QTest::newRow("statement after table")
            << QStringList {"Table t(i,j)", "     a  b", "a    1  2", "Parameter r;"} << 3 << 0
            << SyntaxKind::Declaration;
    QTest::newRow("comment between")
            << QStringList {"Set i / a /", "* comment", "Parameter p;"} << 2 << 0 << SyntaxKind::Declaration;

    // keywords that don't start a statement
    QTest::newRow("keyword in unquoted description")
            << QStringList {"Set i  cities to display in the model / a /;"} << 0 << 17 << SyntaxKind::IdentifierDescription;
    QTest::newRow("keyword starts unquoted description")
            << QStringList {"Variable x  Variable for the price;"} << 0 << 12 << SyntaxKind::IdentifierDescription;
    QTest::newRow("keyword in quoted description")
            << QStringList {"Set i  'set of solve options';"} << 0 << 15 << SyntaxKind::IdentifierDescription;
    QTest::newRow("keyword as part of a label")
            << QStringList {"Set k / set1, display2 /;"} << 0 << 15 << SyntaxKind::AssignmentLabel;
    QTest::newRow("identifier continued in next line")
            << QStringList {"Set i / a /", "    j / b /;"} << 1 << 4 << SyntaxKind::Identifier;

    // after the domain an unquoted description may start with '(' or '['
    QTest::newRow("description starts with parenthesis")
            << QStringList {"Parameter p(i) (cost in $) / a 1 /;"} << 0 << 16 << SyntaxKind::IdentifierDescription;
    QTest::newRow("assignment after description with parenthesis")
            << QStringList {"Parameter p(i) (cost in $) / a 1 /;"} << 0 << 29 << SyntaxKind::AssignmentLabel;
    QTest::newRow("description starts with bracket")
            << QStringList {"Equation e(i)  [balance];"} << 0 << 17 << SyntaxKind::IdentifierDescription;
    QTest::newRow("statement after description with parenthesis")
            << QStringList {"Variable v(i) (price)", "Scalar s;"} << 1 << 0 << SyntaxKind::Declaration;
    // directly after the identifier '(' and '[' still open the domain
    QTest::newRow("domain in brackets")
            << QStringList {"Set j [i] / a /;"} << 0 << 7 << SyntaxKind::IdentifierDim;
}

static void verifyKindAt()
{
    QFETCH(QStringList, lines);
    QFETCH(int, line);
    QFETCH(int, pos);
    QFETCH(SyntaxKind, kind);

    const QList<LineSyntax> syntax = referenceSyntax(lines);
    SyntaxKind found = SyntaxKind::Standard;
    for (const SyntaxRange &range : syntax.at(line).ranges) {
        if (range.start <= pos && range.start + range.length > pos) {
            QVERIFY2(!range.error, "unexpected error mark");
            found = range.kind;
        }
    }
    QCOMPARE(syntaxKindName(found), syntaxKindName(kind));
}

void TestSyntax::testEngine_noSemicolon()
{
    verifyKindAt();
}

void TestSyntax::testEngine_placeholder_data()
{
    QTest::addColumn<QStringList>("lines");
    QTest::addColumn<int>("line");
    QTest::addColumn<int>("pos");
    QTest::addColumn<SyntaxKind>("kind");

    // unnamed parameters: all digits belong to it, there is no closing '%'
    QTest::newRow("unnamed parameter")
            << QStringList {"Set i / %1 /;"} << 0 << 9 << SyntaxKind::UserCompileAttrib;
    QTest::newRow("unnamed parameter with two digits")
            << QStringList {"Set i / %12 /;"} << 0 << 10 << SyntaxKind::UserCompileAttrib;
    QTest::newRow("unnamed parameter followed by percent")
            << QStringList {"Set i / %1% /;"} << 0 << 10 << SyntaxKind::AssignmentLabel;

    // named parameters
    QTest::newRow("named parameter")
            << QStringList {"Set i / %first% /;"} << 0 << 14 << SyntaxKind::UserCompileAttrib;
    QTest::newRow("named parameter in formula")
            << QStringList {"x(%idx%) = 1;"} << 0 << 3 << SyntaxKind::UserCompileAttrib;
    QTest::newRow("named parameter in string")
            << QStringList {"display '%my_par1%';"} << 0 << 17 << SyntaxKind::UserCompileAttrib;
    QTest::newRow("named parameter in dco")
            << QStringList {"$set name %other%"} << 0 << 10 << SyntaxKind::UserCompileAttrib;
    QTest::newRow("named parameter without closing percent")
            << QStringList {"Set i / %first /;"} << 0 << 9 << SyntaxKind::AssignmentLabel;
    QTest::newRow("no named parameter in comment")
            << QStringList {"* %first%"} << 0 << 4 << SyntaxKind::CommentLine;
}

void TestSyntax::testEngine_placeholder()
{
    verifyKindAt();
}

void TestSyntax::testEngine_keywordDoc_data()
{
    QTest::addColumn<QString>("line");
    QTest::addColumn<int>("start");
    QTest::addColumn<QString>("keyword");
    QTest::addColumn<SyntaxKind>("kind");

    // combined declarations
    QTest::newRow("variable") << "Variable x;" << 0 << "Variable" << SyntaxKind::Declaration;
    QTest::newRow("positive variable") << "Positive Variable x;" << 9 << "Variable" << SyntaxKind::Declaration;
    QTest::newRow("binary variables") << "binary variables x;" << 7 << "Variables" << SyntaxKind::Declaration;
    QTest::newRow("singleton set") << "Singleton Set s;" << 10 << "Set" << SyntaxKind::Declaration;

    // options with identifier
    QTest::newRow("option clear") << "option clear = x;" << 7 << "clear" << SyntaxKind::OptionKey;
    QTest::newRow("option kill") << "option limrow=0, kill=x;" << 17 << "kill" << SyntaxKind::OptionKey;
    QTest::newRow("option shuffle") << "option shuffle=x;" << 7 << "shuffle" << SyntaxKind::OptionKey;
    QTest::newRow("option limRow") << "option limRow=0;" << 7 << "LimRow" << SyntaxKind::OptionKey;

    // keywords starting with another keyword
    for (const QString &keyword : {"embeddedCode", "embeddedCodeS", "embeddedCodeV", "continueEmbeddedCode",
                                   "continueEmbeddedCodeS", "continueEmbeddedCodeV"}) {
        QTest::newRow(qPrintable(keyword)) << keyword + " Python:" << 0 << keyword << SyntaxKind::Embedded;
        QTest::newRow(qPrintable(keyword + " colon")) << keyword + ":" << 0 << keyword << SyntaxKind::Embedded;
        QTest::newRow(qPrintable(keyword + " suffix")) << keyword + ".sfx Python:" << 0 << keyword << SyntaxKind::Embedded;
    }

    // abbreviated keywords
    QTest::newRow("solve minimizing") << "solve m minimizing z using minlp;" << 8 << "min" << SyntaxKind::SolveKey;
    QTest::newRow("solve minlp") << "solve m minimizing z using minlp;" << 27 << "MINLP" << SyntaxKind::SolveKey;
}

void TestSyntax::testEngine_keywordDoc()
{
    QFETCH(QString, line);
    QFETCH(int, start);
    QFETCH(QString, keyword);
    QFETCH(SyntaxKind, kind);

    LineSyntax syntax = referenceSyntax({line}).first();
    const int last = start + int(keyword.length()) - 1;
    QCOMPARE(syntax.kindAt(start + 1), int(kind));
    QCOMPARE(syntax.kindAt(last + 1), int(kind));
    const QStringList doc = syntax.docAt(last);
    QCOMPARE(doc.size(), 2);
    QCOMPARE(doc.first().toLower(), keyword.toLower());
    QVERIFY(!doc.last().isEmpty());
}

// ----------------------------------------------------------------------------------------------------------
// SyntaxWorker
// ----------------------------------------------------------------------------------------------------------

void TestSyntax::testWorker_setText()
{
    SyntaxWorker worker;
    WorkerResults results(&worker);
    worker.setText(1, cModel);
    QVERIFY(waitIdle(worker));
    QCOMPARE(worker.lineCount(), cModel.size());
    QCOMPARE(results.lines.size(), cModel.size());

    QList<LineSyntax> reference = referenceSyntax(cModel);
    for (int i = 0; i < cModel.size(); ++i) {
        QCOMPARE(results.lines.value(i)->revision, 1);
        QCOMPARE(results.lines.value(i)->ranges, reference.at(i).ranges);
    }
}

void TestSyntax::testWorker_editPropagates()
{
    SyntaxWorker worker;
    WorkerResults results(&worker);
    worker.setText(1, cModel);
    QVERIFY(waitIdle(worker));
    results.lines.clear();

    // replacing the "$offText" extends the comment block up to the end
    worker.editLines(2, 4, 1, QStringList() << "no end");
    QVERIFY(waitIdle(worker));
    QVERIFY(hasKind(*results.lines.value(5), SyntaxKind::CommentBlock));
    QVERIFY(hasKind(*results.lines.value(6), SyntaxKind::CommentBlock));
    QCOMPARE(results.lines.value(6)->revision, 2);
}

void TestSyntax::testWorker_propagationStops()
{
    SyntaxWorker worker;
    WorkerResults results(&worker);
    worker.setText(1, cModel);
    QVERIFY(waitIdle(worker));
    results.lines.clear();

    // a change inside of the comment block doesn't affect the lines after the block
    worker.editLines(2, 3, 1, QStringList() << "changed comment");
    QVERIFY(waitIdle(worker));
    QVERIFY(results.lines.contains(3));
    QVERIFY(!results.lines.contains(5));
    QVERIFY(!results.lines.contains(6));

    // inserting lines shifts the following ones
    worker.editLines(3, 0, 1, QStringList() << "* new" << "* a comment line");
    QVERIFY(waitIdle(worker));
    QCOMPARE(worker.lineCount(), cModel.size() + 1);
}

void TestSyntax::testWorker_maxLines()
{
    SyntaxWorker worker;
    WorkerResults results(&worker);
    worker.setLimits(0, 3, -1);
    worker.setText(1, cModel);
    QVERIFY(waitIdle(worker));
    QCOMPARE(results.lines.value(0)->state, LineSyntax::Highlighted);
    QCOMPARE(results.lines.value(2)->state, LineSyntax::Highlighted);
    // a new text has no formats, so lines out of limits aren't reported
    QVERIFY(!results.lines.contains(3));

    // reducing the limit reports formerly highlighted lines once as unformatted (to remove their formats)
    results.lines.clear();
    worker.setLimits(1, 2, -1);
    QVERIFY(waitIdle(worker));
    QVERIFY(results.lines.contains(2));
    QCOMPARE(results.lines.value(2)->state, LineSyntax::Unformatted);
    QVERIFY(results.lines.value(2)->ranges.isEmpty());
    QVERIFY(!results.lines.contains(3));

    results.lines.clear();
    worker.rehighlight();
    QVERIFY(waitIdle(worker));
    QVERIFY(!results.lines.contains(2));
}

void TestSyntax::testWorker_syntaxOfLine()
{
    SyntaxWorker worker;
    worker.setText(1, cModel);
    // without processing the queue: the line is highlighted on demand
    LineSyntaxPtr syntax = worker.syntaxOfLine(0);
    QVERIFY(syntax);
    QCOMPARE(syntax->kindAt(2), int(SyntaxKind::CommentLine));
    QVERIFY(!worker.syntaxOfLine(cModel.size()));
    QVERIFY(waitIdle(worker));
}

// ----------------------------------------------------------------------------------------------------------
// SyntaxHighlighter
// ----------------------------------------------------------------------------------------------------------

void TestSyntax::testHighlighter_initial()
{
    QObject parent;
    QTextDocument *doc = createDocument(cModel, &parent);
    SyntaxHighlighter hl(doc);
    QVERIFY(waitIdle(hl));
    QCOMPARE(hl.lineCount(), cModel.size());
    QList<LineSyntax> reference = referenceSyntax(cModel);
    for (int i = 0; i < cModel.size(); ++i) {
        QVERIFY(hl.lineSyntax(i));
        QCOMPARE(hl.lineSyntax(i)->ranges, reference.at(i).ranges);
    }
}

void TestSyntax::testHighlighter_edit()
{
    QObject parent;
    QTextDocument *doc = createDocument(cModel, &parent);
    SyntaxHighlighter hl(doc);
    QVERIFY(waitIdle(hl));

    QTextCursor cursor(doc->findBlockByNumber(4));
    cursor.select(QTextCursor::BlockUnderCursor);
    cursor.removeSelectedText();  // removes "$offText" incl. the preceding line break
    QCOMPARE(hl.lineCount(), cModel.size() - 1);
    QVERIFY(!hl.isIdle());
    QVERIFY(waitIdle(hl));
    QVERIFY(hasKind(*hl.lineSyntax(5), SyntaxKind::CommentBlock));

    cursor.insertText("\n$offText");
    QCOMPARE(hl.lineCount(), cModel.size());
    QVERIFY(waitIdle(hl));
    QList<LineSyntax> reference = referenceSyntax(cModel);
    for (int i = 0; i < cModel.size(); ++i)
        QCOMPARE(hl.lineSyntax(i)->ranges, reference.at(i).ranges);
}

void TestSyntax::testHighlighter_formatsApplied()
{
    QObject parent;
    QTextDocument *doc = createDocument(cModel, &parent);
    SyntaxHighlighter hl(doc);
    QVERIFY(waitIdle(hl));
    QList<QTextLayout::FormatRange> formats = doc->firstBlock().layout()->formats();
    QCOMPARE(formats.size(), 1);
    QCOMPARE(formats.first().format.property(QTextFormat::UserProperty).toInt(), int(SyntaxKind::CommentLine));
    QVERIFY(BlockData::fromTextBlock(doc->findBlockByNumber(1)));
}

void TestSyntax::testHighlighter_syncQueryAfterEdit()
{
    QObject parent;
    QTextDocument *doc = createDocument(cModel, &parent);
    SyntaxHighlighter hl(doc);
    QVERIFY(waitIdle(hl));

    QTextCursor cursor(doc->findBlockByNumber(6));
    cursor.insertText("* ");
    QVERIFY(!hl.lineSyntax(6));  // pending
    int kind = 0;
    int flavor = 0;
    hl.syntaxKind(doc->findBlockByNumber(6).position() + 3, kind, flavor);
    QCOMPARE(kind, int(SyntaxKind::CommentLine));
    QVERIFY(hl.lineSyntax(6));

    QMap<int, QPair<int,int>> blockSyntax;
    hl.scanSyntax(doc->findBlockByNumber(6), blockSyntax);
    QVERIFY(!blockSyntax.isEmpty());
    QVERIFY(waitIdle(hl));
}

void TestSyntax::testHighlighter_pauseResume()
{
    QObject parent;
    QTextDocument *doc = createDocument(cModel, &parent);
    SyntaxHighlighter hl(doc);
    QSignalSpy completed(&hl, &SyntaxHighlighter::completed);
    QVERIFY(waitIdle(hl));

    hl.pause();
    QStringList lines = cModel;
    lines.prepend("$onText");
    doc->setPlainText(lines.join('\n'));
    hl.resume();
    QCOMPARE(hl.lineCount(), lines.size());
    QVERIFY(waitIdle(hl));
    QCOMPARE(completed.count(), 1);
    QList<LineSyntax> reference = referenceSyntax(lines);
    for (int i = 0; i < lines.size(); ++i)
        QCOMPARE(hl.lineSyntax(i)->ranges, reference.at(i).ranges);
}

void TestSyntax::testHighlighter_randomEdits()
{
    QObject parent;
    QStringList model = cModel;
    for (int i = 0; i < 20; ++i) model << cModel;
    QTextDocument *doc = createDocument(model, &parent);
    SyntaxHighlighter hl(doc);

    const QStringList snippets {"\n", "$onText\n", "$offText\n", "* ", "x", "/", "'", ";\n", "Set j;\n"};
    QRandomGenerator rand(4711);
    for (int i = 0; i < 300; ++i) {
        QTextCursor cursor(doc);
        cursor.setPosition(rand.bounded(doc->characterCount() - 1));
        if (rand.bounded(3) == 0) {
            int len = rand.bounded(30);
            cursor.setPosition(qMin(cursor.position() + len, doc->characterCount() - 1), QTextCursor::KeepAnchor);
            cursor.removeSelectedText();
        } else {
            cursor.insertText(snippets.at(rand.bounded(snippets.size())));
        }
        QCOMPARE(hl.lineCount(), doc->blockCount());
        if (i % 7 == 0) QCoreApplication::processEvents();  // let some results arrive in between
    }
    QVERIFY(waitIdle(hl));

    QStringList lines = documentLines(doc);
    QList<LineSyntax> reference = referenceSyntax(lines);
    for (int i = 0; i < lines.size(); ++i) {
        LineSyntaxPtr syntax = hl.lineSyntax(i);
        QVERIFY2(syntax, qPrintable(QString("line %1 has no syntax").arg(i)));
        QVERIFY2(syntax->ranges == reference.at(i).ranges, qPrintable(QString("line %1: %2").arg(i).arg(lines.at(i))));
    }
}

QTEST_MAIN(TestSyntax)
