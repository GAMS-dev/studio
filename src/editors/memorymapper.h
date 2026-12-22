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
#ifndef MEMORYMAPPER_H
#define MEMORYMAPPER_H

#include "abstracttextmapper.h"
#include "logparser.h"
#include <QTimer>
#include <QElapsedTimer>

namespace gams {
namespace studio {

class LogStack {
    QString pendingLine; // only initially isNull()
    QStringList data;
public:
    LogStack() {}
    void setLine(const QString &line = "") { pendingLine = line.isNull() ? "" : line; }
    void commitLine() { if (!pendingLine.isNull()) data << pendingLine; pendingLine = ""; }
    QStringList popLines(bool finish = false) {
        if (finish && !pendingLine.isEmpty()) commitLine();
        QStringList res = data; data.clear();
        return res;
    }
    int count() { return data.count(); }
};

///
/// class MemoryMapper
/// Holds the process log of the last runs in memory.
///
/// Storage: every line of the log gets a permanent id (counting up over all runs). A run stores the lines of its
/// start (head) and its most recent lines (tail). When a run exceeds its size budget, the oldest tail lines are
/// dropped. Ids never change, so references to lines (errors, cursor, top line) stay valid.
///
/// Display: a list of segments maps display lines to line ids. Dropped lines are represented by a single
/// placeholder line. The output of a solver forms a section that can be folded at its header line.
///
class MemoryMapper : public AbstractTextMapper
{
    Q_OBJECT
private: // types
    enum Pending { PendingNothing, PendingBlockCountChange, PendingContentChange };
    Q_DECLARE_FLAGS(Pendings, Pending)

    /// A list of lines in one byte array. Lines can be removed from the front, only the last line can be changed.
    class LineBuffer {
    public:
        int count() const { return int(mStarts.size()) - 1 - mFirst; }
        qint64 bytes() const { return mStarts.last() - mStarts.at(mFirst); }
        QByteArray line(int i) const;
        int lineLength(int i) const { return mStarts.at(mFirst + i + 1) - mStarts.at(mFirst + i); }
        bool isMarked(int i) const { return mFlags.at(mFirst + i); }
        void setLastMarked() { if (count()) mFlags.last() = 1; }
        void appendLine() { mStarts << mStarts.last(); mFlags << 0; }
        void appendToLast(const QByteArray &data);
        void truncateLast();
        int lastLength() const { return count() ? lineLength(count() - 1) : 0; }
        void dropFront(int lineCount);
    private:
        QByteArray mData;
        QList<int> mStarts = {0};   // start of each line in mData plus the end of the last line
        QList<quint8> mFlags;       // per line: 1 if marked
        int mFirst = 0;             // lines before this index have been dropped
    };

    /// A part of a run that can be folded, e.g. the output of a solver
    struct Section {
        qint64 firstId = 0;     // the first line of the section
        qint64 endId = -1;      // the line after the section, -1 while the section is open
        QString title;
        bool collapsed = false;
    };

    /// The lines of one run: the head is kept, the oldest lines of the tail are dropped if the run gets too big
    struct Run {
        qint64 firstId = 0;     // id of the first line
        LineBuffer head;
        LineBuffer tail;
        qint64 dropped = 0;     // count of lines dropped between head and tail
        bool headClosed = false;
        QList<Section> sections;
        qint64 sectionEnd(const Section &section) const { return section.endId < 0 ? endId() : section.endId; }
        qint64 lineCount() const { return head.count() + dropped + tail.count(); }
        qint64 endId() const { return firstId + lineCount(); }
        qint64 tailFirstId() const { return firstId + head.count() + dropped; }
        LineBuffer &openBuffer() { return tail.count() ? tail : head; }
        qint64 openLineId() const { return endId() - 1; }
        bool hasLine(qint64 id) const;
        QByteArray line(qint64 id) const;
        bool isMarked(qint64 id) const;
    };

    /// A part of the display:
    /// - Lines: a sequence of lines
    /// - Omitted: one placeholder line that replaces the lines dropped from a run
    /// - Fold: the hidden lines of a collapsed section (no display line, they are folded into the header line)
    struct Segment {
        enum Kind { Lines, Omitted, Fold };
        Kind kind = Lines;
        int run = 0;
        int section = -1;
        qint64 firstId = 0;
        qint64 lineCount = 0;   // covered line ids (for a placeholder: the hidden lines)
        int displayStart = 0;
        bool isPlaceholder() const { return kind != Lines; }
        int displayCount() const { return kind == Lines ? int(lineCount) : kind == Omitted ? 1 : 0; }
    };

    /// Reference to a display line
    struct LineRef {
        int run = -1;
        qint64 id = -1;
        int segment = -1;
        bool placeholder = false;
        Segment::Kind kind = Segment::Lines;
        bool isValid() const { return run >= 0; }
    };

    /// A text position that is independent of the display: line id and column
    struct TextPos {
        qint64 id = -1;         // -1: invalid
        int col = 0;
        bool operator==(const TextPos &other) const { return id == other.id && col == other.col; }
    };

    template<typename T>
    class RingBuffer {
    public:
        void resize(int size) { dat.resize(size); }
        int size() { return len; }
        void clear() { len = 0; end = 0; }
        T last() { return (end > 0) ? dat.at(end-1) : len ? dat.last() : T(); }
        void append(const T &val) {
            dat[end] = val;
            end = (end+1) % dat.size();
            if (len < dat.size()) ++len;
        }
        QList<T> data() {
            QList<T> res;
            res.reserve(len);
            int start = (len < dat.size()) ? 0 : end;
            for (int i = 0; i < len; ++i)
                res << dat.at((start + i) % dat.size());
            return res;
        }
    private:
        QList<T> dat;
        int end = 0;
        int len = 0;
    };

public:
    /// The folding state of a section, the line numbers are display lines
    struct FoldInfo {
        int header = -1;        // the line that starts the section (e.g. "--- Executing CPLEX ...")
        int last = -1;          // the last line of the section (the header line if collapsed)
        bool folded = false;
        qint64 lineCount = 0;   // the lines of the section (without the header)
        QString title;
        bool isValid() const { return header >= 0; }
    };

    explicit MemoryMapper(QObject *parent = nullptr);
    ~MemoryMapper() override;
    AbstractTextMapper::Kind kind() const override { return AbstractTextMapper::memoryMapper; }

    void setLogParser(LogParser *parser);
    LogParser *logParser();
    void setRunBudget(int headBytes, int tailBytes);
    qint64 size() const override;
    QString text() const;
    bool isShortened() const { return mShortened; }    // lines of the log were dropped to limit the memory
    int runCount() const { return int(mRuns.size()); }
    void startRun() override;
    void endRun() override;
    int firstErrorLine();

    void setVisibleLineCount(int visibleLines) override;
    int visibleLineCount() const override;
    bool setVisibleTopLine(double region) override;
    bool setVisibleTopLine(int lineNr) override;
    int moveVisibleTopLine(int lineDelta) override;
    int visibleTopLine() const override;
    void scrollToPosition() override;
    int maxTopLine() const;

    int lineCount() const override;
    int knownLineNrs() const override;
    QString lines(int localLineNrFrom, int lineCount) const override;
    QString lines(int localLineNrFrom, int lineCount, QList<LineFormat> &formats) const override;
    bool searchText(QRegularExpression searchRegex, QTextDocument::FindFlags flags, bool &continueFind) override;

    QString selectedText() const override;
    QString positionLine() const override;

    void setPosRelative(int localLineNr, int charNr, QTextCursor::MoveMode mode = QTextCursor::MoveAnchor) override;
    void setPosToAbsStart(QTextCursor::MoveMode mode = QTextCursor::MoveAnchor) override;
    void setPosToAbsEnd(QTextCursor::MoveMode mode = QTextCursor::MoveAnchor) override;
    void jumpToPrevParagraph(QTextCursor::MoveMode mode = QTextCursor::MoveAnchor) override;
    void jumpToNextParagraph(QTextCursor::MoveMode mode = QTextCursor::MoveAnchor) override;
    void selectAll() override;
    void clearSelection() override;
    void hideCursor() override;
    void setSelectionDirection(Qt::LayoutDirection direction) override;
    QPoint position(bool local = false) const override;
    QPoint anchor(bool local = false) const override;
    bool hasSelection() const override;
    int selectionSize() const override;

    bool atTail() override;
    void updateSearchSelection() override;
    void clearSearchSelection() override;
    QPoint searchSelectionStart() override;
    QPoint searchSelectionEnd() override;
    void dumpPos() const override;

    QString findClosestLst(const int &localLine);
    void setHideSolverOutput(bool hide);
    bool hideSolverOutput() const { return mHideSolverOutput; }
    bool solverOutputFolded() const;
    FoldInfo foldAt(int displayLine) const;
    int foldHeaderOf(int displayLine) const;
    bool toggleFold(int displayLine);
    void collapseAll(bool collapse);
    void updateTheme();
    void dump();

signals:
    void createMarks(const gams::studio::LogParser::MarkData &marks);
    void appendLines(const QStringList &lines, bool overwritePreviousLine);
    void switchLst(const QString &lstName) const;
    void registerGeneratedFile(const QString &fileName);
    void updateView();

public slots:
    void reset() override;
    void addProcessLog(const QByteArray &data);

private slots:
    void processPending();

private: // methods
    Run *currentRun() const { return mRuns.isEmpty() ? nullptr : mRuns.last(); }
    void appendLineData(const QByteArray &data, bool mark);
    void appendEmptyLine(bool mark = false);
    void clearLastLine();
    void shrinkTail(Run *run);
    void detectSection(Run *run);
    void closeSection(Run *run, qint64 endId);
    bool findSection(qint64 headerId, int &run, int &section) const;
    bool searchSection(int displayLine, const QRegularExpression &regex, bool backwards);
    void parseNewLine();
    void fetchLog();
    void fetchDisplay();
    void runFinished();
    void createErrorMarks(qint64 lineId, bool readErrorText);
    QByteArray lineData(qint64 id) const;
    void recalcLineCount();
    void newPending(Pending pending);
    QString extractLstRef(const QByteArray &line) const;

    // display mapping
    void invalidateDisplay() { mDisplayDirty = true; }
    void updateDisplay() const;
    LineRef refAt(int displayLine) const;
    int displayLineOf(qint64 id) const;
    QString placeholderText(const Segment &segment) const;
    QString displayText(int displayLine) const;
    int lineLength(int displayLine) const { return int(displayText(displayLine).length()); }

    // positions
    QPoint toPoint(const TextPos &pos) const;
    TextPos toPos(const QPoint &point) const;
    QPoint endPosition() const;
    QPoint localPoint(const QPoint &point) const;
    static bool isBefore(const QPoint &p1, const QPoint &p2);

private: // members
    QList<Run*> mRuns;
    QList<QTextCharFormat> mBaseFormat;
    LogParser *mLogParser = nullptr;
    int mHeadBudget = 1024*1024;
    int mTailBudget = 1024*1024;
    bool mHideSolverOutput = false;
    bool mShortened = false;

    // display
    mutable QList<Segment> mSegments;
    mutable int mDisplayLineCount = 0;
    mutable bool mDisplayDirty = true;
    int mLineCount = 0;             // the line count last reported by blockCountChanged

    // view and cursor
    qint64 mTopId = -1;
    TextPos mPosition;
    TextPos mAnchor;
    TextPos mSearchSelectionStart;
    TextPos mSearchSelectionEnd;
    int mCursorColumn = 0;
    int mSearchLine = 0;
    int mSearchCol = 0;
    int mSearchLinesLeft = 0;
    bool mSearchFirstLine = false;

    // errors and marks of the current run
    QList<qint64> mMarksHead;
    RingBuffer<qint64> mMarksTail;
    QList<qint64> mMarkers;
    int mErrCount = 0;
    int mCurrentLstLineRef = -1;
    int mCurrentErrorNr = -1;
    QString mCurrentErrText;

    // updates
    Pendings mPending;
    LogStack mLogStack;
    QElapsedTimer mDisplayCacheChanged;
    QTimer mPendingTimer;
    int mNewLines = 0;
    bool mInstantRefresh = false;
};

} // namespace studio
} // namespace gams

#endif // MEMORYMAPPER_H
