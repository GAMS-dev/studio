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
#include "syntaxworker.h"
#include <QElapsedTimer>
#include <QMetaObject>

namespace gams {
namespace studio {
namespace syntax {

// The time the worker spends on highlighting before it emits the results and handles incoming changes
const int SyntaxWorker::cChunkMilliseconds = 10;

namespace {

/// Replaces count entries at pos of the list by added entries of value, keeping the overlapping entries in place
template<typename T>
void replaceRange(QList<T> &list, int pos, int removed, int added, const T &value)
{
    const int overlap = qMin(removed, added);
    if (added > removed)
        list.insert(pos + overlap, added - removed, value);
    else if (removed > added)
        list.remove(pos + overlap, removed - added);
}

} // namespace

SyntaxWorker::SyntaxWorker(QObject *parent)
    : QObject(parent)
{
    setText(0, QStringList() << QString());
}

SyntaxWorker::~SyntaxWorker()
{}

void SyntaxWorker::setText(int revision, const QStringList &lines)
{
    mRevision = revision;
    mLines = lines;
    if (mLines.isEmpty()) mLines << QString();
    const int count = int(mLines.size());
    mExitCodes = QList<CodeRelationIndex>(count, -1);
    mDirty = QList<bool>(count, false);
    // A new text has no formats yet. This avoids reporting each line beyond the max-lines limit once.
    mHasSyntax = QList<bool>(count, false);
    markDirty(0, count - 1);
}

void SyntaxWorker::editLines(int revision, int fromLine, int removedCount, const QStringList &newLines)
{
    mRevision = revision;
    const int count = int(mLines.size());
    fromLine = qBound(0, fromLine, count);
    removedCount = qBound(0, removedCount, count - fromLine);
    const int addedCount = int(newLines.size());

    replaceRange(mLines, fromLine, removedCount, addedCount, QString());
    for (int i = 0; i < addedCount; ++i)
        mLines[fromLine + i] = newLines.at(i);
    // the exit code of overlapping lines is kept to stop the propagation as early as possible
    replaceRange(mExitCodes, fromLine, removedCount, addedCount, -1);
    replaceRange(mDirty, fromLine, removedCount, addedCount, false);
    replaceRange(mHasSyntax, fromLine, removedCount, addedCount, true);

    if (mLines.isEmpty()) {
        mLines << QString();
        mExitCodes << -1;
        mDirty << false;
        mHasSyntax << true;
    }
    // markDirty lowers mFirstDirty to fromLine, so it stays a valid lower bound for the shifted lines
    mFirstDirty = qMin(mFirstDirty, int(mLines.size()));
    // The exit codes inside the range are positional leftovers, so an unchanged exit code of the last edited line
    // doesn't prove that the entry state of the following line is unchanged -> include the following line.
    markDirty(fromLine, fromLine + addedCount);
}

void SyntaxWorker::setLimits(int revision, int maxLines, int maxLineLength)
{
    mRevision = revision;
    mMaxLines = maxLines;
    mMaxLineLength = maxLineLength;
    markDirty(0, int(mLines.size()) - 1);
}

void SyntaxWorker::rehighlight(int fromLine, int toLine)
{
    markDirty(fromLine, toLine < 0 ? int(mLines.size()) - 1 : toLine);
}

LineSyntaxPtr SyntaxWorker::syntaxOfLine(int line)
{
    if (line < 0 || line >= mLines.size()) return LineSyntaxPtr();
    LineSyntaxPtr res = highlight(line, true);
    if (mFirstDirty < mLines.size()) schedule();
    return res;
}

void SyntaxWorker::markDirty(int fromLine, int toLine)
{
    fromLine = qMax(0, fromLine);
    toLine = qMin(toLine, int(mLines.size()) - 1);
    if (toLine < fromLine) return;
    for (int i = fromLine; i <= toLine; ++i)
        mDirty[i] = true;
    if (fromLine < mFirstDirty) mFirstDirty = fromLine;
    mIdle = false;
    schedule();
}

void SyntaxWorker::schedule()
{
    if (mScheduled) return;
    mScheduled = true;
    QMetaObject::invokeMethod(this, &SyntaxWorker::process, Qt::QueuedConnection);
}

int SyntaxWorker::nextDirty(int fromLine)
{
    for (int i = qMax(fromLine, mFirstDirty); i < mDirty.size(); ++i) {
        if (mDirty.at(i)) {
            mFirstDirty = i;
            return i;
        }
    }
    mFirstDirty = int(mDirty.size());
    return -1;
}

LineSyntaxPtr SyntaxWorker::highlight(int line, bool force)
{
    CodeRelationIndex entry = line > 0 ? mExitCodes.at(line - 1) : 0;
    if (entry < 0) entry = 0;
    CodeRelationIndex exit = 0;
    mDirty[line] = false;

    QSharedPointer<LineSyntax> res;
    if (mMaxLines >= 0 && line >= mMaxLines) {
        // out of limits: only report if the receiver may still have formats for this line
        if (mHasSyntax.at(line) || force)
            res = QSharedPointer<LineSyntax>::create();
        mHasSyntax[line] = false;
    } else {
        res = QSharedPointer<LineSyntax>::create();
        exit = mEngine.highlightLine(mLines.at(line), entry, *res, mMaxLineLength);
        mHasSyntax[line] = true;
    }
    if (res) res->revision = mRevision;

    if (exit != mExitCodes.at(line)) {
        mExitCodes[line] = exit;
        // the state passed to the next line changed
        if (line + 1 < mLines.size()) {
            mDirty[line + 1] = true;
            if (mFirstDirty > line + 1) mFirstDirty = line + 1;
            mIdle = false;
        }
    }
    return res;
}

void SyntaxWorker::process()
{
    mScheduled = false;
    QElapsedTimer timer;
    timer.start();

    QList<LineSyntaxPtr> batch;
    int batchStart = -1;
    bool timeout = false;
    int line = nextDirty(0);
    while (line >= 0) {
        LineSyntaxPtr syntax = highlight(line, false);
        if (syntax) {
            if (batchStart >= 0 && batchStart + batch.size() != line) {
                emit linesHighlighted(mRevision, batchStart, batch);
                batch.clear();
                batchStart = -1;
            }
            if (batchStart < 0) batchStart = line;
            batch << syntax;
        }
        mFirstDirty = line + 1;
        if (timer.elapsed() >= cChunkMilliseconds) {
            timeout = true;
            break;
        }
        line = nextDirty(line + 1);
    }
    if (!batch.isEmpty())
        emit linesHighlighted(mRevision, batchStart, batch);

    if (timeout) {
        // continue later to let queued changes be handled first
        schedule();
    } else if (!mIdle) {
        mIdle = true;
        emit idle(mRevision);
    }
}

} // namespace syntax
} // namespace studio
} // namespace gams
