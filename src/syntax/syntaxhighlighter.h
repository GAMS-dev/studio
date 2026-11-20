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
#ifndef SYNTAXHIGHLIGHTER_H
#define SYNTAXHIGHLIGHTER_H

#include <QObject>
#include <QSyntaxHighlighter>
#include <QTextDocument>
#include <QTextBlock>
#include <QTextCharFormat>
#include "syntaxengine.h"
#include "logger.h"
#include "theme.h"

namespace gams {
namespace studio {
namespace syntax {

class SyntaxWorker;

/// \brief The SyntaxHighlighter connects a QTextDocument to a SyntaxWorker running in the syntax thread.
///
/// The highlighter lives in the GUI thread. It passes all changes of the document to the worker and holds the
/// syntax of each line as reported back by the worker. When results arrive it applies the text formats and the
/// nesting data (BlockData) to the document.
///
/// The synchronous queries (syntaxKind, scanSyntax, ...) are answered from the line list. If the line has been
/// changed and the worker didn't report it yet, the query waits for the worker to highlight that single line.
class SyntaxHighlighter : public QObject
{
    Q_OBJECT
public:
    explicit SyntaxHighlighter(QTextDocument *doc);
    ~SyntaxHighlighter() override;

    void setDocument(QTextDocument *doc, bool wipe = false);
    QTextDocument *document() const;
    void pause();
    void resume();
    int maxLines() const;
    bool setMaxLines(int newMaxLines);
    bool reloadColors();

    /// The number of lines known to the highlighter (equals the block count of the document)
    int lineCount() const { return int(mLines.size()); }
    /// The syntax of the line as last reported by the syntax thread, nullptr if it is pending
    LineSyntaxPtr lineSyntax(int line) const;
    /// The syntax of the line. If it is pending, this waits until the syntax thread processed the line
    LineSyntaxPtr currentLineSyntax(int line);
    /// True if the syntax thread processed all changes
    bool isIdle() const { return mIdle; }

signals:
    void needUnfold(QTextBlock block);
    void completed();       ///> emitted once, when the first highlighting after rehighlight() is completed
    void idle();            ///> emitted each time the syntax thread processed all changes

public slots:
    void rehighlight();
    void rehighlightBlock(const QTextBlock &block);
    void syntaxKind(int position, int &intKind, int &flavor);
    void scanSyntax(const QTextBlock &block, QMap<int, QPair<int,int>> &blockSyntax, int pos = -1);
    void syntaxDocAt(const QTextBlock &block, int pos, QStringList &syntaxDoc);
    void syntaxFlagData(const QTextBlock &block, gams::studio::syntax::SyntaxFlag flag, QString &value);

private slots:
    void contentsChange(int from, int charsRemoved, int charsAdded);
    void linesHighlighted(int revision, int fromLine, const QList<gams::studio::syntax::LineSyntaxPtr> &lines);
    void workerIdle(int revision);

private:
    struct LineEdit {
        int revision;
        int fromLine;
        int removed;
        int added;
    };

    void connectDocument(bool connect);
    void resync();
    int mapLine(int line, int revision) const;
    void pruneEditLog(int revision);
    void applySyntax(const QTextBlock &block, const LineSyntax &syntax);
    void initFormats();
    template<typename Func> void toWorker(Func &&func);

private:
    QTextDocument *mDoc = nullptr;
    SyntaxWorker *mWorker = nullptr;
    QList<LineSyntaxPtr> mLines;            // the syntax of each line, nullptr if pending
    QList<LineEdit> mEditLog;               // edits that the worker might not have processed yet
    QHash<SyntaxKind, QTextCharFormat> mFormats;
    QTextCharFormat mErrorFormat;
    int mRevision = 0;
    int mMaxLines = -1;
    int mMaxLineLength = -1;
    bool mPaused = false;
    bool mIdle = false;
    bool mApplying = false;
    bool mCompletePending = false;
    bool mCompleted = false;

    static const QHash<SyntaxKind, Theme::ColorSlot> cKindColor;
    static const QMap<Theme::ColorSlot, Theme::ColorSlot> cForeToBackground;
};

} // namespace syntax
} // namespace studio
} // namespace gams

#endif // SYNTAXHIGHLIGHTER_H
