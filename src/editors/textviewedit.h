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
#ifndef TEXTVIEWEDIT_H
#define TEXTVIEWEDIT_H

#include "codeedit.h"
#include "abstracttextmapper.h"
#include <QWidget>

namespace gams {
namespace studio {

class MemoryMapper;

class TextViewEdit : public CodeEdit
{
    Q_OBJECT
public:
    TextViewEdit(AbstractTextMapper &mapper, QWidget *parent = nullptr);
    bool showLineNr() const override { return false; }
    bool showFolding() const override;
    bool showCurrentLineMark() const override { return false; }
    QColor foldRangeColor(int line) const override;
    int lineNumberAreaWidth() override;
    int foldState(int line, bool &folded, int *start = nullptr, QString *closingSymbol = nullptr) const override;
    LinePair findFoldBlock(int line, bool onlyThisLine = false) const override;
    QTextBlock findFoldStart(QTextBlock block) const override;
    bool toggleFolding(QTextBlock block) override;
    void foldAll(bool onlyDCO = false) override;
    void unfoldAll() override;
    void protectWordUnderCursor(bool protect);
    bool hasSelection() const override;
    void disconnectTimers() override;
    EditorType type() const override;
    int lineCount();
    int columnCount() const;
    qreal charWidth() const;
    qreal lineHeight() const;
    void setTopShift(int pixels);
    void setColumnOffset(int columnOffset);
    int columnOffset() const;
    void setLineMarked(const QList<bool> &newLineMarked);
    QStringList getEnabledContextActions() override;

signals:
    void keyPressed(QKeyEvent *event);
    void updatePosAndAnchor(bool toWordStart = false);
    void scrollColumns(int columns);
    void positionedByMouse();
    void recalcVisibleLines();
    void topLineMoved();
    void findClosestLstRef(const QTextCursor &cursor);
    void selectWord(int localLine, int charFrom, int charTo);
    void hideSolverOutputChanged(bool hide);
    void lineWrappingRequested(bool wrap);
    void foldingChanged();
    void contextMenuAboutToShow(QMenu *menu);

public slots:
    void copySelection() override;
    void selectAllText() override;
    void clearSelection();
    void scrollStep();

protected:
    friend class TextView;

    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void showLineNrContextMenu(const QPoint &pos) override;
    void recalcWordUnderCursor(bool select = false) override;
    int absoluteBlockNr(const int &localBlockNr) const override;
    int localBlockNr(const int &absoluteBlockNr) const override;
    int textColumnOffset() const override;
    int viewportTopShift() const override;
    void extraSelCurrentLine(QList<QTextEdit::ExtraSelection> &selections) override;
    void extraSelLineMarks(QList<QTextEdit::ExtraSelection>& selections) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    TextLinkType checkLinks(const QPoint &mousePos, bool greedy, QString *fName = nullptr) override;
//    bool viewportEvent(QEvent *event) override;
    QList<int> toolTipLstNumbers(const QPoint &mousePos) override;
    void paintEvent(QPaintEvent *e) override;
    QString getToolTipText(const QPoint &pos) override;

private:
    int topVisibleLine() override;
    MemoryMapper *memoryMapper() const;
    int logLine(int localLine) const;
    int localLine(int logLine, bool lastBlock = false) const;
    int scrollMs(int delta);
    int autoScrollMs();
    void endDrag();

private:
    AbstractTextMapper &mMapper;
    QList<bool> mLineMarked;
    Settings *mSettings;
    qint64 mTopByte = 0;
    bool mClickStart = false;
    bool mDragging = false;
    struct FoldTopRestore {
        int header = -1;    // the section folded from below its header
        int topBefore = -1; // the top line before folding, restored on unfolding
        int topAfter = -1;  // the top line after folding, the restore is skipped if it has changed
    } mFoldTopRestore;
    QTimer mScrollTimer;
    int mScrollDelta = 0;
    int mHScrollDelta = 0;
    QPoint mDragPos;
    int mColumnOffset = 0;
    int mTopShift = 0;                  // pixels the viewport is moved up for smooth vertical scrolling
    int mSubOffset = 0;
    int mDigits = 3;
    bool mKeepWordUnderCursor = false;
};

} // namespace studio
} // namespace gams

#endif // TEXTVIEWEDIT_H
