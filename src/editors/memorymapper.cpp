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
#include "memorymapper.h"
#include "logger.h"
#include "theme.h"

#include <QRegularExpression>

namespace gams {
namespace studio {

enum BaseFormat {old, debug, error, lstLink, fileLink, dirLink, omitted, baseFormatCount};
static const int CErrorBound = 50;          // The count of errors created at the beginning and the end (each the count)
static const int CDirectErrors = 3;         // The count of errors created immediately
static const int CParseLinesMax = 23;       // The maximum count of gathered lines befor updating the display
static const int CRefreshTimeMax = 100;     // The maximum time (in ms) to wait until the output is updated (after changed)
static const int CKeptRunCount = 5;         // The count of runs kept in the log
static const int CMaxLineLength = 1024*1024;// Longer lines are broken
static const int CSearchLinesPerCall = 5000;// The count of lines searched before returning to the event loop

// ================================================================================================ LineBuffer

QByteArray MemoryMapper::LineBuffer::line(int i) const
{
    int from = mStarts.at(mFirst + i);
    return mData.mid(from, mStarts.at(mFirst + i + 1) - from);
}

void MemoryMapper::LineBuffer::appendToLast(const QByteArray &data)
{
    if (!count()) appendLine();
    mData.append(data);
    mStarts.last() += int(data.size());
}

void MemoryMapper::LineBuffer::truncateLast()
{
    if (!count()) return;
    int start = mStarts.at(mStarts.size() - 2);
    mData.truncate(start);
    mStarts.last() = start;
}

void MemoryMapper::LineBuffer::dropFront(int lineCount)
{
    mFirst += qMin(lineCount, count());
    // compact if the dropped part is the larger one
    if (mFirst > 256 && mFirst * 2 > mStarts.size()) {
        int offset = mStarts.at(mFirst);
        mData.remove(0, offset);
        mStarts.remove(0, mFirst);
        mFlags.remove(0, mFirst);
        for (int &start : mStarts)
            start -= offset;
        mFirst = 0;
    }
}

// ================================================================================================ Run

bool MemoryMapper::Run::hasLine(qint64 id) const
{
    if (id < firstId || id >= endId()) return false;
    return id < firstId + head.count() || id >= tailFirstId();
}

QByteArray MemoryMapper::Run::line(qint64 id) const
{
    if (id < firstId || id >= endId()) return QByteArray();
    if (id < firstId + head.count()) return head.line(int(id - firstId));
    if (id >= tailFirstId()) return tail.line(int(id - tailFirstId()));
    return QByteArray();
}

bool MemoryMapper::Run::isMarked(qint64 id) const
{
    if (id < firstId || id >= endId()) return false;
    if (id < firstId + head.count()) return head.isMarked(int(id - firstId));
    if (id >= tailFirstId()) return tail.isMarked(int(id - tailFirstId()));
    return false;
}

// ================================================================================================ MemoryMapper

MemoryMapper::MemoryMapper(QObject *parent) : AbstractTextMapper (parent)
{
    setDelimiter("\n");
    connect(&mPendingTimer, &QTimer::timeout, this, &MemoryMapper::processPending);
    mPendingTimer.setSingleShot(true);
    mPending = PendingNothing;
    mMarksHead.reserve(CErrorBound);
    mMarksTail.resize(CErrorBound);
    updateTheme();
}

MemoryMapper::~MemoryMapper()
{
    qDeleteAll(mRuns);
    mRuns.clear();
    setLogParser(nullptr);
}

void MemoryMapper::updateTheme()
{
    while (mBaseFormat.size() < baseFormatCount) {
        mBaseFormat << QTextCharFormat();
    }
    mBaseFormat[old].setForeground(QColor(125,125,125));
    mBaseFormat[debug].setForeground(QColor(120,150,100));
    mBaseFormat[error].setAnchor(true);
    mBaseFormat[error].setForeground(Theme::color(Theme::Mark_errorFg));
    mBaseFormat[error].setUnderlineColor(Theme::color(Theme::Mark_errorFg));
    mBaseFormat[error].setUnderlineStyle(QTextCharFormat::WaveUnderline);
    mBaseFormat[lstLink].setForeground(Theme::color(Theme::Mark_listingFg));
    mBaseFormat[lstLink].setUnderlineColor(Theme::color(Theme::Mark_listingFg));
    mBaseFormat[lstLink].setUnderlineStyle(QTextCharFormat::SingleUnderline);
    mBaseFormat[fileLink].setForeground(Theme::color(Theme::Mark_fileFg));
    mBaseFormat[fileLink].setUnderlineColor(Theme::color(Theme::Mark_fileFg));
    mBaseFormat[fileLink].setUnderlineStyle(QTextCharFormat::SingleUnderline);
    mBaseFormat[omitted].setForeground(QColor(125,125,125));
    mBaseFormat[omitted].setFontItalic(true);
}

void MemoryMapper::setLogParser(LogParser *parser)
{
    if (mLogParser) delete mLogParser;
    mLogParser = parser;
}

LogParser *MemoryMapper::logParser()
{
    return mLogParser;
}

void MemoryMapper::setRunBudget(int headBytes, int tailBytes)
{
    // a run keeps at least headBytes of its start and tailBytes of its end, the lines in between are dropped
    mHeadBudget = qMax(64, headBytes);
    mTailBudget = qMax(64, tailBytes);
}

qint64 MemoryMapper::size() const
{
    qint64 res = 0;
    for (const Run *run : mRuns)
        res += run->head.bytes() + run->tail.bytes() + run->head.count() + run->tail.count();
    return res;
}

// ------------------------------------------------------------------------------------------------ runs

void MemoryMapper::startRun()
{
    Run *run = new Run();
    run->firstId = mRuns.isEmpty() ? 0 : mRuns.last()->endId();
    run->head.appendLine();
    mRuns << run;
    while (mRuns.size() > CKeptRunCount) {
        delete mRuns.takeFirst();
        mShortened = true;
    }
    invalidateDisplay();

    mMarkers.clear();       // ids of remembered marks of current run (persists until next run)
    mMarksHead.clear();     // temp top lines with marks (converted to markers at end of run)
    mMarksTail.clear();     // temp bottom lines with marks (converted to markers at end of run)
    mErrCount = 0;
    mCurrentLstLineRef = -1;
    mCurrentErrorNr = -1;
    mCurrentErrText.clear();
    mInstantRefresh = false;
    mNewLines = 0;
    recalcLineCount();
    newPending(PendingContentChange);
}

void MemoryMapper::endRun()
{
    if (Run *run = currentRun()) {
        // the output of a run ends with an empty line, so the last text line isn't at the bottom edge of the view
        if (run->openBuffer().lastLength())
            appendEmptyLine();
        // the empty last line isn't part of a section
        closeSection(run, run->openLineId());
        invalidateDisplay();
        recalcLineCount();
    }
    processPending();
    fetchLog();
    runFinished();
}

void MemoryMapper::runFinished()
{
    Run *run = currentRun();
    mMarkers.clear();
    mMarkers.reserve(mMarksHead.size() + mMarksTail.size());
    const QList<qint64> tail = mMarksTail.data();
    for (const qint64 id : std::as_const(mMarksHead))
        if (run && run->hasLine(id)) mMarkers << id;
    for (const qint64 id : tail)
        if (run && run->hasLine(id) && (mMarkers.isEmpty() || mMarkers.last() < id)) mMarkers << id;

    for (int i = CDirectErrors; i < mMarkers.size(); ++i) {
        createErrorMarks(mMarkers.at(i), true);
    }

    mMarksHead.clear();
    mMarksTail.clear();
    recalcLineCount();
}

int MemoryMapper::firstErrorLine()
{
    if (mMarkers.isEmpty()) return -1;
    return displayLineOf(mMarkers.first());
}

void MemoryMapper::reset()
{
    qDeleteAll(mRuns);
    mRuns.clear();
    mShortened = false;
    mMarkers.clear();
    mMarksHead.clear();
    mMarksTail.clear();
    mTopId = -1;
    mPosition = TextPos();
    mAnchor = TextPos();
    mSearchSelectionStart = TextPos();
    mSearchSelectionEnd = TextPos();
    setSearchSelectionActive(false);
    AbstractTextMapper::reset();
    setDelimiter("\n");
    invalidateDisplay();
    recalcLineCount();
    newPending(PendingBlockCountChange);
    newPending(PendingContentChange);
}

// ------------------------------------------------------------------------------------------------ adding data

void MemoryMapper::addProcessLog(const QByteArray &data)
{
    if (!currentRun()) startRun();
    QByteArray midData;
    bool remote = data.startsWith("[]");
    int start = (remote ? 2 : 0);

    for (int i = start ; i < data.length() ; ++i) {
        // check for line breaks
        if (data.at(i) == '\r' || data.at(i) == '\n') {
            int len = i-start;
            if (len) {
                midData.setRawData(data.data()+start, uint(len));
                appendLineData(midData, remote);
            }
            while (i < data.length() && (data.at(i) == '\r' || data.at(i) == '\n')) {
                if (data.at(i) == '\n')
                    appendEmptyLine(remote);
                ++i;
            }
            if (i > 0 && data.at(i-1) == '\r' ) {
                clearLastLine();
                mInstantRefresh = true;
            }
            start = i;
        }
    }
    if (start < data.length()) {
        midData.setRawData(data.data()+start, uint(data.length()-start));
        appendLineData(midData, remote);
    }
    recalcLineCount();
}

void MemoryMapper::appendLineData(const QByteArray &data, bool mark)
{
    Run *run = currentRun();
    if (run->openBuffer().lastLength() + data.size() > CMaxLineLength)
        appendEmptyLine(mark);
    LineBuffer &buffer = run->openBuffer();
    buffer.appendToLast(data);
    if (mark) buffer.setLastMarked();
    invalidateDisplay();
    parseNewLine();
}

void MemoryMapper::appendEmptyLine(bool mark)
{
    mLogStack.commitLine();
    if (mLogStack.count() >= CParseLinesMax)
        fetchLog();

    Run *run = currentRun();
    if (mark) run->openBuffer().setLastMarked();
    detectSection(run);
    if (!run->headClosed && run->head.bytes() >= mHeadBudget)
        run->headClosed = true;
    if (run->headClosed) {
        run->tail.appendLine();
        shrinkTail(run);
    } else {
        run->head.appendLine();
    }
    invalidateDisplay();

    mInstantRefresh = false;
    newPending(PendingContentChange);
}

void MemoryMapper::shrinkTail(Run *run)
{
    // drop the oldest lines of the tail (but never the open last line)
    qint64 bytes = run->tail.bytes();
    int drop = 0;
    while (bytes > mTailBudget && drop < run->tail.count() - 1) {
        bytes -= run->tail.lineLength(drop);
        ++drop;
    }
    if (!drop) return;
    run->tail.dropFront(drop);
    run->dropped += drop;
    mShortened = true;
}

void MemoryMapper::detectSection(Run *run)
{
    // checks the last line of the run, which has just been completed
    QByteArray line = run->line(run->openLineId());
    if (!line.startsWith("--- ") && !line.startsWith("*** ")) return;
    bool solverStart = line.startsWith("--- Executing ") && !line.startsWith("--- Executing after solve");
    bool hasOpenSection = !run->sections.isEmpty() && run->sections.last().endId < 0;
    if (hasOpenSection && (solverStart || line.startsWith("--- Reading solution") || line.startsWith("--- Job ")
                           || line.startsWith("--- Executing after solve") || line.startsWith("*** Status"))) {
        closeSection(run, run->openLineId());
    }
    if (solverStart) {
        // "--- Executing CPLEX (Solvelink=2): elapsed 0:00:00.003"
        int end = int(line.indexOf(' ', 14));
        int colon = int(line.indexOf(':', 14));
        if (end < 0 || (colon >= 0 && colon < end)) end = colon;
        Section section;
        section.firstId = run->openLineId() + 1;
        section.title = QString::fromUtf8(line.mid(14, end < 0 ? -1 : end - 14)).trimmed();
        if (section.title.isEmpty()) section.title = "Solver";
        section.collapsed = mHideSolverOutput;
        run->sections << section;
    }
}

void MemoryMapper::closeSection(Run *run, qint64 endId)
{
    if (run->sections.isEmpty() || run->sections.last().endId >= 0) return;
    if (endId <= run->sections.last().firstId)
        run->sections.removeLast();     // empty section
    else
        run->sections.last().endId = endId;
}

void MemoryMapper::setHideSolverOutput(bool hide)
{
    mHideSolverOutput = hide;
    for (Run *run : std::as_const(mRuns)) {
        for (Section &section : run->sections)
            section.collapsed = hide;
    }
    invalidateDisplay();
    recalcLineCount();
    newPending(PendingContentChange);
}

bool MemoryMapper::solverOutputFolded() const
{
    bool hasSection = false;
    for (const Run *run : std::as_const(mRuns)) {
        for (const Section &section : run->sections) {
            if (!section.collapsed) return false;
            hasSection = true;
        }
    }
    return hasSection || mHideSolverOutput;
}

void MemoryMapper::collapseAll(bool collapse)
{
    for (Run *run : std::as_const(mRuns)) {
        for (Section &section : run->sections)
            section.collapsed = collapse;
    }
    invalidateDisplay();
    recalcLineCount();
    newPending(PendingContentChange);
}

bool MemoryMapper::findSection(qint64 headerId, int &run, int &section) const
{
    for (int r = int(mRuns.size()) - 1; r >= 0; --r) {
        const Run *ru = mRuns.at(r);
        if (headerId < ru->firstId) continue;
        if (headerId >= ru->endId()) return false;
        for (int s = 0; s < ru->sections.size(); ++s) {
            if (ru->sections.at(s).firstId == headerId + 1) {
                run = r;
                section = s;
                return true;
            }
        }
        return false;
    }
    return false;
}

MemoryMapper::FoldInfo MemoryMapper::foldAt(int displayLine) const
{
    FoldInfo res;
    LineRef ref = refAt(displayLine);
    int r, s;
    if (!ref.isValid() || ref.placeholder || !findSection(ref.id, r, s)) return res;
    const Run *run = mRuns.at(r);
    const Section &section = run->sections.at(s);
    res.header = displayLine;
    res.folded = section.collapsed;
    res.lineCount = run->sectionEnd(section) - section.firstId;
    res.last = section.collapsed ? displayLine : displayLineOf(run->sectionEnd(section) - 1);
    res.title = section.title;
    return res;
}

int MemoryMapper::foldHeaderOf(int displayLine) const
{
    LineRef ref = refAt(displayLine);
    if (!ref.isValid()) return -1;
    int r, s;
    if (!ref.placeholder && findSection(ref.id, r, s)) return displayLine;
    // the line is part of an expanded section
    const Run *run = mRuns.at(ref.run);
    for (const Section &section : run->sections) {
        if (!section.collapsed && ref.id >= section.firstId && ref.id < run->sectionEnd(section)
                && run->hasLine(section.firstId - 1))
            return displayLineOf(section.firstId - 1);
    }
    return -1;
}

bool MemoryMapper::toggleFold(int displayLine)
{
    LineRef ref = refAt(displayLine);
    int r, s;
    if (!ref.isValid() || ref.placeholder || !findSection(ref.id, r, s)) return false;
    Section &section = mRuns.at(r)->sections[s];
    section.collapsed = !section.collapsed;
    invalidateDisplay();
    recalcLineCount();
    newPending(PendingContentChange);
    return true;
}

void MemoryMapper::clearLastLine()
{
    Run *run = currentRun();
    if (run->openBuffer().lastLength()) {
        run->openBuffer().truncateLast();
        invalidateDisplay();
    }
    mLogStack.setLine();

    if (mNewLines)
        newPending(PendingContentChange);
    mInstantRefresh = true;
}

void MemoryMapper::parseNewLine()
{
    if (!mNewLines)
        mDisplayCacheChanged.start();

    Run *run = currentRun();
    const qint64 lineId = run->openLineId();
    const QByteArray data = run->line(lineId);
    const int start = 0;
    const int end = int(data.size());

    QString line;
    int lastLinkStart = -1;
    int lstLine = -1;
    mLogParser->quickParse(data, start, end, line, lastLinkStart, lstLine);
    if (mCurrentLstLineRef >= 0) {
        if (end >= start+3 && data.at(start)==' ') {
            if (mCurrentErrText.isEmpty()) {
                mCurrentErrText.append(mCurrentErrorNr >= 0 ? QString("%1\t").arg(mCurrentErrorNr) : "\t");
            } else {
                mCurrentErrText.append("\n\t");
            }
            mCurrentErrText += line.trimmed();
        } else {
            emit mLogParser->setErrorText(mCurrentLstLineRef, mCurrentErrText);
            mCurrentErrText.clear();
            mCurrentLstLineRef = -1;
            mCurrentErrorNr = -1;
        }
    }
    if (mErrCount < CDirectErrors && lstLine >= 0) {
        mCurrentLstLineRef = lstLine;
        if (line.startsWith("*** Error ") && line.length() > 25) {
            int i = 9;
            while (line.size() > i+1 && line.at(i+1) == ' ') ++i;
            int len = 0;
            while (line.size() > i+len+1 && line.at(i+len+1) >= '0' && line.at(i+len+1) <= '9') ++len;
            bool ok = false;
            if (len > 0) mCurrentErrorNr = line.mid(i, len+1).toInt(&ok);
            if (!ok) mCurrentErrorNr = -1;
        }
    }

    if (lastLinkStart >= start) {
        if (lastLinkStart+6 < end && data.mid(lastLinkStart+1, 4) == "FIL:") {
            int i = lastLinkStart+6;
            QChar delim = data.at(i-1);
            if (delim == '\"' || delim == '\'') {
                int j = i;
                while (j < end && data.at(j) != delim) ++j;
                if (j < end) {
                    emit registerGeneratedFile(data.mid(i, j-i));
                }
            }
        }
        if (lastLinkStart > start+line.length() || line.startsWith("*** Error")) {
            if (mErrCount < CErrorBound) {
                if (mMarksHead.isEmpty() || mMarksHead.last() != lineId) {
                    mMarksHead << lineId;
                    if (mErrCount < CDirectErrors) {
                        createErrorMarks(lineId, false);
                    }
                    ++mErrCount;
                }
            } else if (!mMarksTail.size() || mMarksTail.last() != lineId) {
                ++mErrCount;
                mMarksTail.append(lineId);
            }
        }
    }

    // update log-file cache
    mLogStack.setLine(line);

    if (mInstantRefresh) {
        // last line has to be overwritten - update immediately
        recalcLineCount();
        processPending();
    }
    ++mNewLines;
}

void MemoryMapper::createErrorMarks(qint64 lineId, bool readErrorText)
{
    QByteArray data = lineData(lineId);
    QString rawLine;
    bool hasError = false;
    LogParser::MarksBlockState mbState;
    mLogParser->parseLine(data, rawLine, hasError, mbState);
    if (!mbState.switchLst.isEmpty()) {
        emit switchLst(mbState.switchLst);
        mbState.switchLst = QString();
    }
    if (readErrorText && mbState.errData.errNr > 0) {
        // compile-time error have descriptions in the following lines
        while (true) {
            data = lineData(++lineId);
            if (!data.startsWith("   ")) break;
            if (mbState.errData.text.isEmpty()) {
                mbState.errData.text.append(QString("%1\t").arg(mbState.errData.errNr));
            } else
                mbState.errData.text.append("\n\t");
            mbState.errData.text += data.trimmed();
        }
        if (!mbState.errData.text.isEmpty())
            emit mLogParser->setErrorText(mbState.errData.lstLine, mbState.errData.text);
    }
    emit createMarks(mbState.marks);
}

/// \brief The text of the lines that are currently kept by the mapper, without placeholders of dropped lines.
QString MemoryMapper::text() const
{
    QStringList lines;
    auto add = [this, &lines](const QByteArray &data) {
        if (!mLogParser) {
            lines << QString::fromUtf8(data);
            return;
        }
        QString rawLine;
        bool hasError;
        LogParser::MarksBlockState mbState;
        lines << mLogParser->parseLine(data, rawLine, hasError, mbState);
    };
    for (const Run *run : mRuns) {
        for (int i = 0; i < run->head.count(); ++i)
            add(run->head.line(i));
        for (int i = 0; i < run->tail.count(); ++i)
            add(run->tail.line(i));
    }
    return lines.join('\n');
}

QByteArray MemoryMapper::lineData(qint64 id) const
{
    for (int i = int(mRuns.size()) - 1; i >= 0; --i) {
        if (id >= mRuns.at(i)->firstId)
            return mRuns.at(i)->line(id);
    }
    return QByteArray();
}

void MemoryMapper::fetchLog()
{
    if (mLogStack.count())
        emit appendLines(mLogStack.popLines(), false);
}

void MemoryMapper::fetchDisplay()
{
    emit updateView();
    mNewLines = 0;
    mInstantRefresh = false;
}

void MemoryMapper::recalcLineCount()
{
    int count = lineCount();
    if (mLineCount != count) {
        mLineCount = count;
        newPending(PendingBlockCountChange);
    }
}

void MemoryMapper::newPending(MemoryMapper::Pending pending)
{
    if (mPending == PendingNothing) {
        mDisplayCacheChanged.start();
    }
    mPending.setFlag(pending);

    if (mDisplayCacheChanged.elapsed() > CRefreshTimeMax) {
        processPending();
    } else if (!mPendingTimer.isActive() || mPendingTimer.remainingTime() < 10) {
        mPendingTimer.start(2*CRefreshTimeMax);
    }
}

void MemoryMapper::processPending()
{
    mPendingTimer.stop();
    if (mPending.testFlag(PendingBlockCountChange)) {
        emit blockCountChanged();
    }
    if (mPending.testFlag(PendingContentChange)) {
        fetchDisplay();
    }
    mPending = PendingNothing;
}

// ------------------------------------------------------------------------------------------------ links

QString MemoryMapper::extractLstRef(const QByteArray &line) const
{
    int lastCh = int(line.size()) - 1;
    if (lastCh < 7 || line.at(lastCh) != ']') return QString();
    int firstCh = lastCh-1;
    while (firstCh >= 0 && line.at(firstCh) != '[')
        --firstCh;
    if (firstCh < 0) return QString();
    QString res = line.mid(firstCh+1, lastCh-firstCh-1);
    if (!res.startsWith("LST:") && !res.startsWith("LS2:")) return QString();
    return res;
}

QString MemoryMapper::findClosestLst(const int &localLine)
{
    LineRef ref = refAt(visibleTopLine() + localLine);
    Run *run = currentRun();
    if (!ref.isValid() || ref.placeholder || ref.run != mRuns.size()-1) return QString();

    // take previous line while in error description (line starts with space)
    qint64 back = ref.id;
    while (run->hasLine(back) && run->line(back).startsWith(' '))
        --back;
    // take next line while in error description (line starts with space)
    qint64 fore = ref.id;
    while (run->hasLine(fore) && run->line(fore).startsWith(' '))
        ++fore;

    // look for next lst-link in both directions
    for (int count = 0; count <= 1000; ++count) {
        bool backValid = run->hasLine(back);
        bool foreValid = run->hasLine(fore);
        if (!backValid && !foreValid) break;
        QString href = backValid ? extractLstRef(run->line(back)) : QString();
        if (!href.isEmpty()) return href;
        href = foreValid ? extractLstRef(run->line(fore)) : QString();
        if (!href.isEmpty()) return href;
        if (backValid) --back;
        if (foreValid) ++fore;
    }
    return QString();
}

// ------------------------------------------------------------------------------------------------ display mapping

void MemoryMapper::updateDisplay() const
{
    if (!mDisplayDirty) return;
    mSegments.clear();
    int display = 0;
    for (int i = 0; i < mRuns.size(); ++i) {
        const Run *run = mRuns.at(i);

        // collect the parts of the run that aren't shown as lines, sorted by their first id
        QList<Segment> parts;
        for (int s = 0; s < run->sections.size(); ++s) {
            const Section &section = run->sections.at(s);
            if (!section.collapsed) continue;
            Segment seg;
            seg.kind = Segment::Fold;
            seg.section = s;
            seg.firstId = section.firstId;
            seg.lineCount = run->sectionEnd(section) - section.firstId;
            parts << seg;
        }
        // the dropped lines, except those in collapsed sections
        qint64 dropFrom = run->firstId + run->head.count();
        const qint64 dropTo = dropFrom + run->dropped;
        const QList<Segment> folds = parts;
        for (const Segment &fold : folds) {
            if (dropFrom >= dropTo) break;
            if (!fold.lineCount || fold.firstId + fold.lineCount <= dropFrom) continue;
            if (fold.firstId > dropFrom) {
                Segment seg;
                seg.kind = Segment::Omitted;
                seg.firstId = dropFrom;
                seg.lineCount = qMin(fold.firstId, dropTo) - dropFrom;
                parts << seg;
            }
            dropFrom = fold.firstId + fold.lineCount;
        }
        if (dropFrom < dropTo) {
            Segment seg;
            seg.kind = Segment::Omitted;
            seg.firstId = dropFrom;
            seg.lineCount = dropTo - dropFrom;
            parts << seg;
        }
        std::stable_sort(parts.begin(), parts.end(), [](const Segment &a, const Segment &b) {
            return a.firstId < b.firstId;
        });

        // build the segments of the run
        qint64 pos = run->firstId;
        for (Segment seg : std::as_const(parts)) {
            if (seg.firstId > pos) {
                Segment lines;
                lines.run = i;
                lines.firstId = pos;
                lines.lineCount = seg.firstId - pos;
                lines.displayStart = display;
                display += lines.displayCount();
                mSegments << lines;
                pos = seg.firstId;
            }
            seg.run = i;
            seg.displayStart = display;
            display += seg.displayCount();
            mSegments << seg;
            pos = qMax(pos, seg.firstId + seg.lineCount);
        }
        if (pos < run->endId()) {
            Segment lines;
            lines.run = i;
            lines.firstId = pos;
            lines.lineCount = run->endId() - pos;
            lines.displayStart = display;
            display += lines.displayCount();
            mSegments << lines;
        }
    }
    mDisplayLineCount = display;
    mDisplayDirty = false;
}

MemoryMapper::LineRef MemoryMapper::refAt(int displayLine) const
{
    updateDisplay();
    LineRef res;
    if (displayLine < 0 || displayLine >= mDisplayLineCount) return res;
    auto it = std::upper_bound(mSegments.cbegin(), mSegments.cend(), displayLine,
                               [](int line, const Segment &seg) { return line < seg.displayStart; });
    const Segment &seg = *(--it);
    res.segment = int(it - mSegments.cbegin());
    res.run = seg.run;
    res.placeholder = seg.isPlaceholder();
    res.kind = seg.kind;
    res.id = seg.isPlaceholder() ? seg.firstId : seg.firstId + (displayLine - seg.displayStart);
    return res;
}

int MemoryMapper::displayLineOf(qint64 id) const
{
    updateDisplay();
    if (mSegments.isEmpty()) return 0;
    if (id < mSegments.first().firstId) return 0;
    auto it = std::upper_bound(mSegments.cbegin(), mSegments.cend(), id,
                               [](qint64 id, const Segment &seg) { return id < seg.firstId; });
    const Segment &seg = *(--it);
    if (id >= seg.firstId + seg.lineCount || seg.kind == Segment::Fold)
        return qMax(0, seg.displayStart + seg.displayCount() - 1);  // hidden lines map to the header line
    return seg.displayStart + (seg.isPlaceholder() ? 0 : int(id - seg.firstId));
}

QString MemoryMapper::placeholderText(const Segment &segment) const
{
    return QString("... %1 lines omitted ...").arg(segment.lineCount);
}

QString MemoryMapper::displayText(int displayLine) const
{
    LineRef ref = refAt(displayLine);
    if (!ref.isValid()) return QString();
    if (ref.placeholder) return placeholderText(mSegments.at(ref.segment));
    QByteArray data = mRuns.at(ref.run)->line(ref.id);
    if (!mLogParser) return QString::fromUtf8(data);
    QString rawLine;
    bool hasError;
    LogParser::MarksBlockState mbState;
    return mLogParser->parseLine(data, rawLine, hasError, mbState);
}

int MemoryMapper::lineCount() const
{
    updateDisplay();
    return mDisplayLineCount;
}

int MemoryMapper::knownLineNrs() const
{
    return lineCount();
}

QString MemoryMapper::lines(int localLineNrFrom, int lineCount) const
{
    QStringList res;
    int from = visibleTopLine() + localLineNrFrom;
    int to = qMin(from + lineCount, this->lineCount());
    for (int i = qMax(0, from); i < to; ++i)
        res << displayText(i);
    return res.join('\n');
}

QString MemoryMapper::lines(int localLineNrFrom, int lineCount, QList<LineFormat> &formats) const
{
    if (debugMode())
        localLineNrFrom /= 2;
    formats.reserve(lineCount);
    QStringList res;
    LogParser::MarksBlockState mbState;
    mbState.deep = false;
    QString rawLine;
    int from = qMax(0, visibleTopLine() + localLineNrFrom);
    int to = qMin(from + lineCount, this->lineCount());
    for (int i = from; i < to; ++i) {
        LineRef ref = refAt(i);
        if (ref.placeholder) {
            QString text = placeholderText(mSegments.at(ref.segment));
            if (debugMode()) {
                res << "";
                formats << LineFormat();
            }
            res << text;
            formats << LineFormat(0, int(text.length()), mBaseFormat.at(omitted));
            continue;
        }
        const Run *run = mRuns.at(ref.run);
        QByteArray lineData = run->line(ref.id);
        if (lineData.isEmpty()) {
            if (debugMode()) {
                res << "";
                formats << LineFormat();
            }
            res << "";
            formats << LineFormat();
        } else {
            bool hasError = false;
            QString line = mLogParser->parseLine(lineData, rawLine, hasError, mbState);
            if (!mbState.switchLst.isEmpty()) {
                emit switchLst(mbState.switchLst);
                mbState.switchLst = QString();
            }
            if (debugMode()) {
                res << rawLine;
                formats << LineFormat(0, int(rawLine.length()), mBaseFormat.at(debug));
            }
            res << line;
            if (ref.run < mRuns.size() - 1) {
                formats << LineFormat(0, int(line.length()), mBaseFormat.at(old));
            } else if (mbState.marks.hasMark()) {
                if (mbState.marks.hasErr()) {
                    QString hRef = mbState.marks.errRef.isEmpty() ? mbState.marks.hRef : mbState.marks.errRef;
                    formats << LineFormat(4, int(line.length()), mBaseFormat.at(error), hRef);
                    if (!mbState.marks.hRef.isEmpty()) {
                        formats.last().extraLstFormat = &mBaseFormat.at(lstLink);
                        formats.last().extraLstHRef = mbState.marks.hRef;
                    }
                } else if (mbState.marks.hRef.startsWith("FIL:")) {
                    formats << LineFormat(4, int(line.length()), mBaseFormat.at(fileLink), mbState.marks.hRef);
                } else if (mbState.marks.hRef.startsWith("LST:") || mbState.marks.hRef.startsWith("LS2:")) {
                    formats << LineFormat(4, int(line.length()), mBaseFormat.at(lstLink), mbState.marks.hRef);
                } else if (mbState.marks.hRef.startsWith("DIR:")) {
                    formats << LineFormat(4, int(line.length()), mBaseFormat.at(fileLink), mbState.marks.hRef);
                } else {
                    formats << LineFormat();
                }
            } else if (hasError) {
                formats << LineFormat(0, int(line.length()), mBaseFormat.at(error));
            } else {
                formats << LineFormat();
            }
        }
        if (run->isMarked(ref.id))
            formats.last().lineMarked = true;
    }
    return res.join('\n');
}

// ------------------------------------------------------------------------------------------------ view

void MemoryMapper::setVisibleLineCount(int visibleLines)
{
    AbstractTextMapper::setVisibleLineCount(visibleLines);
}

int MemoryMapper::visibleLineCount() const
{
    return AbstractTextMapper::visibleLineCount() / (debugMode() ? 2 : 1);
}

bool MemoryMapper::setVisibleTopLine(double region)
{
    return setVisibleTopLine(int(region * lineCount()));
}

int MemoryMapper::maxTopLine() const
{
    // the same limit as the scrollbar of the TextView
    return qMax(0, lineCount() - reducedVisibleLineCount());
}

bool MemoryMapper::setVisibleTopLine(int lineNr)
{
    int validLineNr = qMax(0, qMin(lineNr, maxTopLine()));
    LineRef ref = refAt(validLineNr);
    mTopId = ref.isValid() ? ref.id : -1;
    return lineNr == validLineNr;
}

int MemoryMapper::moveVisibleTopLine(int lineDelta)
{
    if (debugMode())
        lineDelta /= 2;
    int tl = visibleTopLine();
    setVisibleTopLine(tl + lineDelta);
    return tl + lineDelta - visibleTopLine();
}

int MemoryMapper::visibleTopLine() const
{
    if (mTopId < 0) return 0;
    int line = displayLineOf(mTopId);
    return qMax(0, qMin(line, maxTopLine()));
}

void MemoryMapper::scrollToPosition()
{
    int localLine = position(true).y();
    if (localLine < visibleLineCount() / 5 || localLine == cursorBeyondEnd || localLine > (visibleLineCount() * 4) / 5)
        setVisibleTopLine(position().y() - visibleLineCount() / 2);
}

bool MemoryMapper::atTail()
{
    return visibleTopLine() + visibleLineCount() >= lineCount();
}

// ------------------------------------------------------------------------------------------------ positions

QPoint MemoryMapper::toPoint(const TextPos &pos) const
{
    if (pos.id < 0) return QPoint(0, cursorInvalid);
    return QPoint(pos.col, displayLineOf(pos.id));
}

MemoryMapper::TextPos MemoryMapper::toPos(const QPoint &point) const
{
    TextPos res;
    LineRef ref = refAt(point.y());
    if (!ref.isValid()) return res;
    res.id = ref.id;
    res.col = point.x();
    return res;
}

QPoint MemoryMapper::endPosition() const
{
    int lines = lineCount();
    if (!lines) return QPoint();
    return QPoint(lineLength(lines-1), lines-1);
}

QPoint MemoryMapper::localPoint(const QPoint &point) const
{
    int localLine = point.y() - visibleTopLine();
    if (point.y() < 0) return QPoint(0, cursorInvalid);
    if (localLine < 0) return QPoint(0, cursorBeforeStart);
    if (localLine > visibleLineCount()) return QPoint(0, cursorBeyondEnd);
    return QPoint(point.x(), localLine);
}

bool MemoryMapper::isBefore(const QPoint &p1, const QPoint &p2)
{
    return p1.y() < p2.y() || (p1.y() == p2.y() && p1.x() < p2.x());
}

QPoint MemoryMapper::position(bool local) const
{
    QPoint pos = toPoint(mPosition);
    return local ? localPoint(pos) : pos;
}

QPoint MemoryMapper::anchor(bool local) const
{
    QPoint anc = toPoint(mAnchor);
    return local ? localPoint(anc) : anc;
}

void MemoryMapper::setPosRelative(int localLineNr, int charNr, QTextCursor::MoveMode mode)
{
    if (!lineCount()) return;
    bool toEnd = (localLineNr >= 0) && (charNr == -1);
    bool keepCol = (charNr == -2);
    if (toEnd) --localLineNr;
    int absLine = qMax(0, qMin(visibleTopLine() + localLineNr, lineCount()-1));
    if (keepCol) charNr = mCursorColumn;
    int len = lineLength(absLine);
    charNr = toEnd ? len : qMin(len, qMax(0, charNr));
    if (!keepCol) mCursorColumn = charNr;
    mPosition = toPos(QPoint(charNr, absLine));
    if (mode == QTextCursor::MoveAnchor)
        mAnchor = mPosition;
}

void MemoryMapper::setPosToAbsStart(QTextCursor::MoveMode mode)
{
    mCursorColumn = 0;
    mPosition = toPos(QPoint(0, 0));
    if (mode == QTextCursor::MoveAnchor)
        mAnchor = mPosition;
}

void MemoryMapper::setPosToAbsEnd(QTextCursor::MoveMode mode)
{
    mPosition = toPos(endPosition());
    mCursorColumn = mPosition.col;
    if (mode == QTextCursor::MoveAnchor)
        mAnchor = mPosition;
}

void MemoryMapper::jumpToPrevParagraph(QTextCursor::MoveMode mode)
{
    // move to the previous empty line
    int line = position().y() - 1;
    while (line > 0 && !displayText(line).isEmpty())
        --line;
    if (line <= 0) {
        setPosToAbsStart(mode);
    } else {
        mCursorColumn = 0;
        mPosition = toPos(QPoint(0, line));
        if (mode == QTextCursor::MoveAnchor)
            mAnchor = mPosition;
    }
    scrollToPosition();
}

void MemoryMapper::jumpToNextParagraph(QTextCursor::MoveMode mode)
{
    // move to the next empty line
    int lines = lineCount();
    int line = position().y() + 1;
    while (line < lines && !displayText(line).isEmpty())
        ++line;
    if (line >= lines - 1) {
        setPosToAbsEnd(mode);
    } else {
        mCursorColumn = 0;
        mPosition = toPos(QPoint(0, line));
        if (mode == QTextCursor::MoveAnchor)
            mAnchor = mPosition;
    }
    scrollToPosition();
}

void MemoryMapper::selectAll()
{
    mAnchor = toPos(QPoint(0, 0));
    mPosition = toPos(endPosition());
}

void MemoryMapper::clearSelection()
{
    mAnchor = mPosition;
}

void MemoryMapper::hideCursor()
{
    mPosition = TextPos();
    mAnchor = TextPos();
}

void MemoryMapper::setSelectionDirection(Qt::LayoutDirection direction)
{
    if (mPosition == mAnchor) return;
    bool forward = !isBefore(toPoint(mPosition), toPoint(mAnchor));
    Qt::LayoutDirection currentDirection = forward ? Qt::LeftToRight : Qt::RightToLeft;
    if (currentDirection != direction)
        qSwap(mAnchor, mPosition);
}

bool MemoryMapper::hasSelection() const
{
    if (mPosition.id < 0) return false;
    return toPoint(mPosition) != toPoint(mAnchor);
}

QString MemoryMapper::selectedText() const
{
    if (!hasSelection()) return QString();
    QPoint p1 = toPoint(mAnchor);
    QPoint p2 = toPoint(mPosition);
    if (p1.y() < 0) p1 = QPoint(0, 0);
    if (isBefore(p2, p1)) qSwap(p1, p2);
    QStringList res;
    for (int line = p1.y(); line <= p2.y(); ++line) {
        QString text = displayText(line);
        if (line == p2.y()) text.truncate(p2.x());
        if (line == p1.y()) text.remove(0, p1.x());
        res << text;
    }
    return res.join('\n');
}

int MemoryMapper::selectionSize() const
{
    if (!hasSelection()) return 0;
    QPoint p1 = toPoint(mAnchor);
    QPoint p2 = toPoint(mPosition);
    if (p1.y() < 0) p1 = QPoint(0, 0);
    if (isBefore(p2, p1)) qSwap(p1, p2);
    qint64 bytes = 0;
    for (int line = p1.y(); line <= p2.y(); ++line) {
        LineRef ref = refAt(line);
        if (!ref.isValid()) break;
        bytes += (ref.placeholder ? 30 : mRuns.at(ref.run)->line(ref.id).size()) + 1;
    }
    // To avoid time-consuming double codec-conversion: estimate with factor *2 (1 Byte in storage is 2 Bytes in Memory)
    qint64 res = bytes * 2;
    if (res > INT_MAX / 20) {
        DEB() << "Selection too big for clipboard";
        return 0;
    }
    return int(res);
}

QString MemoryMapper::positionLine() const
{
    if (!lineCount() || mPosition.id < 0) return QString();
    return displayText(position().y());
}

void MemoryMapper::updateSearchSelection()
{
    QPoint pos = toPoint(mPosition);
    QPoint anc = toPoint(mAnchor);
    bool posFirst = isBefore(pos, anc);
    mSearchSelectionStart = posFirst ? mPosition : mAnchor;
    mSearchSelectionEnd = posFirst ? mAnchor : mPosition;
    setSearchSelectionActive(!(mSearchSelectionStart == mSearchSelectionEnd));
}

void MemoryMapper::clearSearchSelection()
{
    mSearchSelectionStart = TextPos();
    mSearchSelectionEnd = TextPos();
    setSearchSelectionActive(false);
}

QPoint MemoryMapper::searchSelectionStart()
{
    return mSearchSelectionStart.id < 0 ? QPoint() : toPoint(mSearchSelectionStart);
}

QPoint MemoryMapper::searchSelectionEnd()
{
    return mSearchSelectionEnd.id < 0 ? QPoint() : toPoint(mSearchSelectionEnd);
}

bool MemoryMapper::searchText(QRegularExpression searchRegex, QTextDocument::FindFlags flags, bool &continueFind)
{
    int lines = lineCount();
    if (!lines) {
        continueFind = false;
        return false;
    }
    bool backwards = flags.testFlag(QTextDocument::FindBackward);
    if (!continueFind) {
        QPoint start = position();
        if (hasSelection()) {
            QPoint pos = position();
            QPoint anc = anchor();
            bool posFirst = isBefore(pos, anc);
            start = (backwards == posFirst) ? pos : anc;
        }
        if (start.y() < 0) start = QPoint(0, 0);
        mSearchLine = qMin(start.y(), lines - 1);
        mSearchCol = start.x();
        mSearchLinesLeft = lines + 1;   // +1: the start line is searched again completely after wrapping around
        mSearchFirstLine = true;
        continueFind = true;
    }

    for (int i = 0; i < CSearchLinesPerCall && mSearchLinesLeft > 0; ++i) {
        if (mSearchLine >= lines) mSearchLine = lines - 1;
        LineRef ref = refAt(mSearchLine);
        // the lines folded into a header line follow its text. Backwards they are searched when coming from below.
        if (backwards && !mSearchFirstLine && searchSection(mSearchLine, searchRegex, true)) {
            scrollToPosition();
            continueFind = false;
            return true;
        }
        if (ref.isValid() && !ref.placeholder) {
            QString text = displayText(mSearchLine);
            QRegularExpressionMatch match;
            qsizetype index = -1;
            if (backwards) {
                if (mSearchCol >= 0) text.truncate(mSearchCol);
                index = text.lastIndexOf(searchRegex, -1, &match);
            } else {
                index = text.indexOf(searchRegex, qMax(0, mSearchCol), &match);
            }
            if (index >= 0) {
                mAnchor = toPos(QPoint(int(index), mSearchLine));
                mPosition = toPos(QPoint(int(index + match.capturedLength()), mSearchLine));
                mCursorColumn = mPosition.col;
                scrollToPosition();
                continueFind = false;
                return true;
            }
        }
        if (!backwards && searchSection(mSearchLine, searchRegex, false)) {
            scrollToPosition();
            continueFind = false;
            return true;
        }
        mSearchFirstLine = false;
        --mSearchLinesLeft;
        if (backwards) {
            mSearchLine = mSearchLine > 0 ? mSearchLine - 1 : lines - 1;
            mSearchCol = -1;
        } else {
            mSearchLine = (mSearchLine + 1) % lines;
            mSearchCol = 0;
        }
    }
    continueFind = mSearchLinesLeft > 0;
    return false;
}

bool MemoryMapper::searchSection(int displayLine, const QRegularExpression &regex, bool backwards)
{
    // searches the lines of a collapsed section and expands it if the text has been found
    LineRef ref = refAt(displayLine);
    int r, s;
    if (!ref.isValid() || ref.placeholder || !findSection(ref.id, r, s)) return false;
    Run *run = mRuns.at(r);
    Section &section = run->sections[s];
    if (!section.collapsed) return false;
    const qint64 count = run->sectionEnd(section) - section.firstId;
    for (qint64 i = 0; i < count; ++i) {
        qint64 id = backwards ? section.firstId + count - 1 - i : section.firstId + i;
        if (!run->hasLine(id)) continue;
        QString rawLine;
        bool hasError;
        LogParser::MarksBlockState mbState;
        QString text = mLogParser ? mLogParser->parseLine(run->line(id), rawLine, hasError, mbState)
                                  : QString::fromUtf8(run->line(id));
        QRegularExpressionMatch match;
        qsizetype index = backwards ? text.lastIndexOf(regex, -1, &match) : text.indexOf(regex, 0, &match);
        if (index >= 0) {
            section.collapsed = false;
            invalidateDisplay();
            recalcLineCount();
            mAnchor = TextPos{id, int(index)};
            mPosition = TextPos{id, int(index + match.capturedLength())};
            mCursorColumn = mPosition.col;
            return true;
        }
    }
    return false;
}

// ------------------------------------------------------------------------------------------------ debug

void MemoryMapper::dumpPos() const
{
    DEB() << "pos: " << position() << "  anc: " << anchor() << "  top: " << visibleTopLine()
          << "  visible: " << visibleLineCount() << "  keepcol: " << mCursorColumn;
}

void MemoryMapper::dump()
{
    updateDisplay();
    DEB() << "---- size: " << size() << "  lineCount: " << lineCount();
    for (int i = 0; i < mRuns.size(); ++i) {
        const Run *run = mRuns.at(i);
        DEB() << "RUN " << i << " ids " << run->firstId << "-" << run->endId() << "  head: " << run->head.count()
              << " (" << run->head.bytes() << " bytes)  dropped: " << run->dropped
              << "  tail: " << run->tail.count() << " (" << run->tail.bytes() << " bytes)";
    }
    for (const Segment &seg : std::as_const(mSegments)) {
        DEB() << "  SEG run " << seg.run << "  ids " << seg.firstId << "+" << seg.lineCount << "  display "
              << seg.displayStart << (seg.kind == Segment::Fold ? " fold" : seg.kind == Segment::Omitted ? " omitted" : "");
    }
}

} // namespace studio
} // namespace gams
