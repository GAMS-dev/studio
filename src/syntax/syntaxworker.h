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
#ifndef SYNTAXWORKER_H
#define SYNTAXWORKER_H

#include <QObject>
#include <QStringList>
#include "syntaxengine.h"

namespace gams {
namespace studio {
namespace syntax {

/// \brief The SyntaxWorker keeps a copy of the lines of a document and highlights them in the background.
///
/// The worker is meant to live in its own thread. All changes are passed in by queued slot calls together with a
/// revision number. The results are reported in chunks by linesHighlighted() and tagged with the revision of the
/// text they have been computed for. The worker doesn't use any GUI object, so it can be tested without a thread
/// by calling the slots directly.
class SyntaxWorker : public QObject
{
    Q_OBJECT
public:
    explicit SyntaxWorker(QObject *parent = nullptr);
    ~SyntaxWorker() override;

    /// Highlights the line immediately (with the current state of the previous line) and returns the syntax.
    /// Must be called in the thread of the worker.
    LineSyntaxPtr syntaxOfLine(int line);
    int lineCount() const { return int(mLines.size()); }
    int revision() const { return mRevision; }
    bool isIdle() const { return mIdle; }

public slots:
    /// Replaces the whole text
    void setText(int revision, const QStringList &lines);
    /// Replaces removedCount lines starting at fromLine by newLines
    void editLines(int revision, int fromLine, int removedCount, const QStringList &newLines);
    /// Sets the highlighting limits (-1 for unlimited) and rehighlights all lines
    void setLimits(int revision, int maxLines, int maxLineLength);
    /// Marks the lines fromLine to toLine (-1 for the last line) to be rehighlighted
    void rehighlight(int fromLine = 0, int toLine = -1);

signals:
    /// Reports the syntax of consecutive lines starting at fromLine, computed for the text of the revision
    void linesHighlighted(int revision, int fromLine, const QList<gams::studio::syntax::LineSyntaxPtr> &lines);
    /// All lines of the revision are highlighted
    void idle(int revision);

private slots:
    void process();

private:
    void markDirty(int fromLine, int toLine);
    void schedule();
    int nextDirty(int fromLine);
    LineSyntaxPtr highlight(int line, bool force);

private:
    SyntaxEngine mEngine;
    QStringList mLines;
    QList<CodeRelationIndex> mExitCodes;    // state at the end of each line, -1 if unknown
    QList<bool> mDirty;                     // the line needs to be highlighted
    QList<bool> mHasSyntax;                 // the receiver may hold formats for this line
    int mFirstDirty = 0;                    // there is no dirty line before this one
    int mRevision = 0;
    int mMaxLines = -1;
    int mMaxLineLength = -1;
    bool mScheduled = false;
    bool mIdle = true;

    static const int cChunkMilliseconds;
};

} // namespace syntax
} // namespace studio
} // namespace gams

#endif // SYNTAXWORKER_H
