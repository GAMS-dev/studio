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
#ifndef TEXTVIEW_H
#define TEXTVIEW_H

#include "abstracttextmapper.h"
#include "syntax/textmarkrepo.h"
#include "editors/abstractedit.h"
#include "editors/logparser.h"
#include <QAbstractScrollArea>
#include <QPlainTextEdit>
#include <QStringBuilder>
#include <QScrollBar>
#include <QTextBlock>

namespace gams {
namespace studio {

class TextViewEdit;
class LogParser;

class TextView : public QAbstractScrollArea
{
    Q_OBJECT
public:
    enum TextKind { FileText, MemoryText };

    explicit TextView(TextKind kind, QWidget *parent = nullptr);
    ~TextView() override;

    bool loadFile(const QString &fileName, const QString &encoding, bool initAnchor);
    TextKind kind() const;
    void prepareRun();
    void endRun();
    qint64 size() const;
    int lineCount() const;
    int knownLines() const;
    void zoomIn(int range = 1);
    void zoomOut(int range = 1);
    bool jumpTo(int lineNr, int charNr, int length = 0, bool focus = false);
    QPoint position() const;                // JM: changes on Debug / pos only in regular lines
    QPoint anchor() const;                  // JM: changes on Debug / no selection
    bool hasSelection() const;              // JM: changes on Debug / no selection
    void copySelection();
    QString selectedText() const;
    QString wordUnderCursor() const;
    QString currentFindSelection(bool keep);
    void selectAllText();
    void clearSelection();
    AbstractEdit *edit();
    void setLineWrapMode(QPlainTextEdit::LineWrapMode mode);
    void setFindTerm(const QRegularExpression &rex, QTextDocument::FindFlags options);
    bool findText(const QRegularExpression &rex, QTextDocument::FindFlags options, bool next);
    bool searchText(const QRegularExpression &searchRegex, QTextDocument::FindFlags flags, bool &continueFind);
    void lockSelectedFind();
    bool hasSelectedFind();
    void clearSelectedFind();
    void searchInSelection(const QRegularExpression &searchRegex, FileMeta *file, QList<search::Result> *results,
                           QHash<FileId, SortedIntMap> *lines, bool showResults);
    void clearSearchSelection();
    void setSearchSelectionActive(bool active);
    TextKind textKind() const;
    void setLogParser(LogParser *logParser);
    LogParser *logParser() const;
    void reset();
    void setDebugMode(bool debug);
    void invalidate();
    void jumpToEnd();
    void setLineMarker(int line);
    int firstErrorLine();
    void print(QPagedPaintDevice *printer);
    QString memoryText() const;
    bool isMemoryTextShortened() const;   // lines of a long log were dropped from the memory
    int memoryRunCount() const;           // the runs in the log
    void scrollSynchronize(int dx, int dy);

signals:
    void addProcessLog(const QByteArray &data);
    void blockCountChanged();
    void loadAmountChanged(int knownLineCount);
    void selectionChanged();
    void continueFindPressed(bool backwards);
    void continueSearchPressed(bool backwards);
    void hasHRef(const QString &href, QString &fileName);
    void jumpToHRef(const QString &href);
    void createMarks(const LogParser::MarkData &marks);
    void appendLines(const QStringList &lines, bool overwritePreviousLine);
    void switchLst(const QString &lstName);
    void registerGeneratedFile(const QString &fileName);
    void scrolled(QWidget *widget, int dx, int dy);
    void contextMenuAboutToShow(QMenu *menu);

public slots:
    void updateExtraSelections();
    void updateTheme();
    void updateView();
    void selectWord(int localLine, int charFrom, int charTo);

private slots:
    void outerScrollAction(int action);
    void horizontalScrollChanged(int value);
    void editKeyPressEvent(QKeyEvent *event);
    void updatePosAndAnchor(bool toWordStart = false);
    void findClosestLstRef(const QTextCursor &cursor);
    void setHideSolverOutput(bool hide);
    void refreshFolding();
    void updateVScrollZone();

protected slots:
    void marksChanged(const QSet<int> &dirtyLines = QSet<int>());
    void recalcVisibleLines();
    void topLineMoved();

protected:
    friend class FileMeta;
    void setMarks(const LineMarks *marks);
    const LineMarks* marks() const;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;

private:
    void init();
    void updateMargins();
    void adjustSearchSelection();
    void updateHScrollZone(int maxLineLength);
    bool ensureCursorColumnVisible();
    void scrollHPixels(qreal dx);
    void applyInnerHScroll();
    void scrollVPixels(qreal dy);
    void scrollVPixelsWrapped(qreal dy);
    void moveTopLines(int lines);
    QList<qreal> docLineHeights() const;
    qreal visibleHeight() const;
    qreal maxTopShift() const;
    void ensureCursorRowVisible();
    bool moveCursorByRow(bool up, QTextCursor::MoveMode mode);
    void applyInnerVScroll();
    int toDocColumn(int column, const QTextBlock &block) const;

private:
    TextKind mTextKind;
    const int mDocChanging = 0;
    bool mInit = true;
    int mColumnOffset = 0;                  // first visible line column (value of the fake h-scrollbar)
    qreal mSubPixel = 0.0;                  // pixels scrolled beyond mColumnOffset (smooth wheel scrolling)
    bool mKeepSubPixel = false;
    int mDocColumn = 0;                     // first line column in the document (mColumnOffset minus a buffer)
    int mCurrentDocColumn = -1;
    int mCurrentColumnCount = -1;
    bool mApplyingInnerHScroll = false;
    qreal mSubLine = 0.0;                   // pixels scrolled beyond the visible top line (smooth wheel scrolling)
    int mSubLineTop = 0;                    // the visible top line mSubLine belongs to
    QList<int> mLineLengths;                // full length of the lines in the document
    int mWheelAxis = 0;                     // Qt::Orientation locked for the current touchpad gesture, 0 if none
    bool mWrapLines = false;                // wrapped lines: no horizontal scrolling, mSubLine may span several rows
    bool mWrapScrolling = false;            // the scrollbar is moved by scrollVPixelsWrapped

    AbstractTextMapper *mMapper = nullptr;
    TextViewEdit *mEdit;
    QPair<QPoint, int> mFindSpan;
    bool *mStayAtTail = nullptr;
    bool mSliderStartedAtTail = false;
    int mSliderMouseStart = 0;
    QPoint mScrollPos;
    int mCurrentVisibleTopLine = -1;
    int mCurrentDataLength = -1;
    QList<LineFormat> mCurrentFormats;
    QString mCurrentWord;

private:

    class ChangeKeeper {
        int &changeCounter;
    public:
        ChangeKeeper(const int &_changeCounter) : changeCounter(const_cast<int&>(_changeCounter)) {++changeCounter;}
        ~ChangeKeeper() {--changeCounter;}
    };
};


} // namespace studio
} // namespace gams

#endif // TEXTVIEW_H
