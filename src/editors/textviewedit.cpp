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
#include "textviewedit.h"
#include "memorymapper.h"
#include "search/searchdialog.h"
#include "search/searchlocator.h"
#include "keys.h"
#include "theme.h"
#include "logger.h"
#include <QMenu>
#include <QPainter>
#include <QMessageBox>
#include <QScrollBar>
#include <QTextLayout>
#include <QGuiApplication>

namespace gams {
namespace studio {

static const int CAnyModifier = Qt::ShiftModifier|Qt::AltModifier|Qt::ControlModifier|Qt::MetaModifier;

TextViewEdit::TextViewEdit(AbstractTextMapper &mapper, QWidget *parent)
    : CodeEdit(parent), mMapper(mapper), mSettings(Settings::settings())
{
    setMarks(nullptr);
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    setAllowBlockEdit(false);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    disconnect(&wordDelayTimer(), &QTimer::timeout, this, &CodeEdit::updateExtraSelections);
    setMouseTracking(true);
    connect(&mScrollTimer, &QTimer::timeout, this, &TextViewEdit::scrollStep);
}

void TextViewEdit::protectWordUnderCursor(bool protect)
{
    mKeepWordUnderCursor = protect;
}

bool TextViewEdit::hasSelection() const
{
    return mMapper.hasSelection();
}

void TextViewEdit::clearSelection()
{
    mMapper.clearSelection();
    emit updatePosAndAnchor();
}

void TextViewEdit::disconnectTimers()
{
    CodeEdit::disconnectTimers();
}

AbstractEdit::EditorType TextViewEdit::type() const
{
    return LstView;
}

int TextViewEdit::lineCount()
{
    QFontMetricsF metric(font());
    qreal lineHeight = qCeil(qMax(metric.lineSpacing(), metric.boundingRect("Äg").height()));
    return qFloor(qreal(viewport()->height() - mTopShift) / lineHeight);
}

qreal TextViewEdit::charWidth() const
{
    return qMax(1.0, QFontMetricsF(font()).horizontalAdvance(' '));
}

qreal TextViewEdit::lineHeight() const
{
    // all rows have the same height, a wrapped block has several rows
    QTextBlock block = document()->firstBlock();
    qreal height = block.isValid() ? blockBoundingRect(block).height() : 0.0;
    if (height > 0.0 && block.layout() && block.layout()->lineCount() > 1)
        height /= block.layout()->lineCount();
    return qMax(1.0, height > 0.0 ? height : QFontMetricsF(font()).lineSpacing());
}

void TextViewEdit::setTopShift(int pixels)
{
    if (pixels == mTopShift) return;
    mTopShift = pixels;
    QMargins margins = viewportMargins();
    setViewportMargins(margins.left(), profilerHeaderHeight() - mTopShift, margins.right(), margins.bottom());
}

int TextViewEdit::viewportTopShift() const
{
    return mTopShift;
}

int TextViewEdit::columnCount() const
{
    qreal width = viewport()->width() - 2 * document()->documentMargin();
    return qMax(1, qCeil(width / charWidth()));
}

void TextViewEdit::setColumnOffset(int columnOffset)
{
    mColumnOffset = columnOffset;
}

int TextViewEdit::columnOffset() const
{
    return mColumnOffset;
}

int TextViewEdit::textColumnOffset() const
{
    return mColumnOffset;
}

void TextViewEdit::copySelection()
{
    int selSize = mMapper.selectionSize();
    if (selSize < 0) {
        QMessageBox::information(this, "Large selection", "Your selection is too large for the clipboard");
        return;
    }
    if (selSize > 5*1024*1024) {
        QStringList list;
        list << "KB" << "MB" << "GB";
        QStringListIterator i(list);
        QString unit("bytes");
        while (selSize >= 1024.0 && i.hasNext()) {
            unit = i.next();
            selSize = int(selSize / 1024.0);
        }
        QString text = QString("Your selection is very large (%1 %2). Do you want to proceed?").arg(selSize,'f',2).arg(unit);
        QMessageBox::StandardButton choice = QMessageBox::question(this, "Large selection", text);
        if (choice != QMessageBox::Yes) return;
    }
    mMapper.copyToClipboard();
}

void TextViewEdit::selectAllText()
{
    mMapper.selectAll();
    emit updatePosAndAnchor();
}

void TextViewEdit::scrollStep()
{
    // stop if the release got lost (e.g. macOS touchpad tap-to-click)
    if (!mDragging || !QGuiApplication::mouseButtons().testFlag(Qt::LeftButton)) {
        endDrag();
        return;
    }
    if (!mScrollDelta && !mHScrollDelta) {
        mScrollTimer.stop();
        return;
    }
    if (mScrollDelta) {
        qreal d = mScrollDelta / 8.0;
        int lines = qMax(1, qRound((2.0 + d * d) * scrollMs(mScrollDelta) / 1000.0));
        mMapper.moveVisibleTopLine(mScrollDelta > 0 ? lines : -lines);
    }
    if (mHScrollDelta) {
        qreal overshoot = qAbs(mHScrollDelta) / 4.0;
        int columns = qMax(1, qRound(overshoot * overshoot));
        emit scrollColumns(mHScrollDelta > 0 ? columns : -columns);
        emit topLineMoved(); // rebuilds the document if not done by scrollColumns (e.g. when only scrolled vertically)
        QPoint pos(qBound(0, mDragPos.x(), viewport()->width() - 1), qBound(mTopShift, mDragPos.y(), viewport()->height() - 1));
        QTextCursor cursor = cursorForPosition(pos);
        mMapper.setPosRelative(cursor.blockNumber(), mColumnOffset + cursor.positionInBlock(), QTextCursor::KeepAnchor);
        emit updatePosAndAnchor();
    } else if (lineWrapMode() != QPlainTextEdit::NoWrap) {
        // the document reaches beyond the view: extend the selection to the visible edge
        emit topLineMoved();
        QPoint pos(qBound(0, mDragPos.x(), viewport()->width() - 1), mScrollDelta > 0 ? viewport()->height() - 1 : mTopShift);
        QTextCursor cursor = cursorForPosition(pos);
        mMapper.setPosRelative(cursor.blockNumber(), mColumnOffset + cursor.positionInBlock(), QTextCursor::KeepAnchor);
        emit updatePosAndAnchor();
    } else {
        QTextCursor cursor = QTextCursor(document());
        if (mScrollDelta > 0) {
            cursor.movePosition(QTextCursor::End);
            cursor.movePosition(QTextCursor::Left);
        }
        mMapper.setPosRelative(cursor.blockNumber(), mColumnOffset + cursor.positionInBlock(), QTextCursor::KeepAnchor);
        emit topLineMoved();
    }
    int msec = autoScrollMs();
    if (msec != mScrollTimer.interval())
        mScrollTimer.setInterval(msec);
}

int TextViewEdit::scrollMs(int delta)
{
    qreal d = delta / 8.0;
    return qMax(20, qRound(1000.0 / (2.0 + d * d)));
}

void TextViewEdit::endDrag()
{
    mDragging = false;
    mScrollDelta = 0;
    mHScrollDelta = 0;
    mScrollTimer.stop();
}

int TextViewEdit::autoScrollMs()
{
    const int CHorizontalScrollMs = 100;
    int msec = mScrollDelta ? scrollMs(mScrollDelta) : CHorizontalScrollMs;
    if (mHScrollDelta) msec = qMin(msec, CHorizontalScrollMs);
    return msec;
}

void TextViewEdit::setLineMarked(const QList<bool> &newLineMarked)
{
    mLineMarked = newLineMarked;
}

QStringList TextViewEdit::getEnabledContextActions()
{
    QStringList res;
    QMenu *menu = createStandardContextMenu();
    for (auto i = menu->actions().count()-1; i >= 0; --i) {
        QAction *act = menu->actions().at(i);
        if (act->objectName() == "select-all" && !blockEdit()) {
            if (act->isEnabled()) res << act->objectName();
        } else if (act->objectName() == "edit-copy" && mMapper.hasSelection()) {
            res << act->objectName();
        }
    }
    return res;
}

void TextViewEdit::keyPressEvent(QKeyEvent *event)
{
//    if (event->key() == Qt::Key_Control) {
//        QPoint pos = mapFromGlobal(QCursor::pos());
//        QTextCursor cursor = cursorForPosition(pos);
//        emit findNearLst(cursor, false);
//        // modify the mouse-cursor if link found (done==true)
//    }
    if (event->key() >= Qt::Key_Home && event->key() <= Qt::Key_PageDown) {
        emit keyPressed(event);
        if (!event->isAccepted())
            CodeEdit::keyPressEvent(event);
    } else if (event == Hotkey::SelectAll) {
        selectAllText();
    } else if (event == Hotkey::Copy) {
        copySelection();
    } else {
        CodeEdit::keyPressEvent(event);
    }
}

void TextViewEdit::contextMenuEvent(QContextMenuEvent *e)
{
    QMenu *menu = createStandardContextMenu();
    QAction *lastAct = nullptr;
    for (int i = menu->actions().count()-1; i >= 0; --i) {
        QAction *act = menu->actions().at(i);
        if (act->objectName() == "select-all") {
            if (blockEdit()) act->setEnabled(false);
            menu->removeAction(act);
            act->disconnect();
            act->setIcon(QIcon());
            connect(act, &QAction::triggered, this, &CodeEdit::selectAllText);
            menu->insertAction(lastAct, act);
        } else if (act->objectName() == "edit-paste" && act->isEnabled()) {
            menu->removeAction(act);
            act->disconnect();
        } else if (act->objectName() == "edit-cut") {
            menu->removeAction(act);
            act->disconnect();
        } else if (act->objectName() == "edit-copy") {
            menu->removeAction(act);
            act->disconnect();
            act->setEnabled(mMapper.hasSelection());
            act->setShortcut(QKeySequence("Ctrl+C"));
            act->setIcon(Theme::icon(":/%1/copy"));
            connect(act, &QAction::triggered, this, &TextViewEdit::copySelection);
            menu->insertAction(lastAct, act);
        } else if (act->objectName() == "edit-delete") {
            menu->removeAction(act);
            act->disconnect();
        } else if (act->isSeparator() && lastAct && lastAct->objectName() == "select-all") {
            menu->removeAction(act);
            menu->insertAction(nullptr, act);
            act = lastAct;
        }
        lastAct = act;
    }
    QAction act("Clear Log", this);
    QAction foldAct(this);
    if (mMapper.kind() == AbstractTextMapper::memoryMapper) {
        connect(&act, &QAction::triggered, &mMapper, &AbstractTextMapper::reset);
        menu->addAction(&act);
        // unfold if all solver outputs are folded, otherwise fold them all
        const bool fold = !static_cast<MemoryMapper&>(mMapper).solverOutputFolded();
        foldAct.setText(fold ? "Collapse Solver Output" : "Show Solver Output");
        connect(&foldAct, &QAction::triggered, this, [this, fold]() {
            mSettings->setBool(skEdHideSolverOutput, fold);
            emit hideSolverOutputChanged(fold);
        });
        menu->addAction(&foldAct);
    }
    // only this view, the settings hold the default for new views
    QAction wrapAct("Line Wrapping", this);
    wrapAct.setCheckable(true);
    wrapAct.setChecked(lineWrapMode() != QPlainTextEdit::NoWrap);
    connect(&wrapAct, &QAction::toggled, this, &TextViewEdit::lineWrappingRequested);
    menu->addAction(&wrapAct);
    emit contextMenuAboutToShow(menu);

    menu->exec(e->globalPos());
    delete menu;
}

void TextViewEdit::showLineNrContextMenu(const QPoint &pos)
{
    QContextMenuEvent e(QContextMenuEvent::Mouse, QPoint(0, pos.y()), viewport()->mapToGlobal(pos));
    contextMenuEvent(&e);
}

void TextViewEdit::recalcWordUnderCursor(bool select)
{
    if (!mKeepWordUnderCursor) {
        CodeEdit::recalcWordUnderCursor(select);
    }
}

int TextViewEdit::absoluteBlockNr(const int &localBlockNr) const
{
    int res = mMapper.visibleTopLine();
    if (res < 0) {
        res -= localBlockNr;
    } else {
        res += localBlockNr;
    }
    return res;
}

int TextViewEdit::localBlockNr(const int &absoluteBlockNr) const
{
    int res = mMapper.visibleTopLine();
    if (res < 0) {
        res = absoluteBlockNr + res + 1;
    } else {
        res = absoluteBlockNr - res + 1;
    }
    return res;
}

void TextViewEdit::extraSelCurrentLine(QList<QTextEdit::ExtraSelection> &selections)
{
    Q_UNUSED(selections)
    return;
}

void TextViewEdit::extraSelLineMarks(QList<QTextEdit::ExtraSelection> &selections)
{
    QTextBlock block = firstVisibleBlock();
    int i = 0;
    while (block.isValid()) {
        if (mLineMarked.size() > i && mLineMarked.at(i)) {
            QTextEdit::ExtraSelection selection;
            selection.format.setBackground(toColor(Theme::Edit_logRemoteBk));
            selection.format.setProperty(QTextFormat::FullWidthSelection, true);
            appendBlockSelection(selections, selection, block);
        }
        block = block.next();
        ++i;
    }
}

void TextViewEdit::mousePressEvent(QMouseEvent *e)
{
    setCursorWidth(2);
    mDragging = e->button() == Qt::LeftButton && e->buttons() == Qt::LeftButton;
    if (!marks() || marks()->isEmpty()) {
        QTextCursor cursor = cursorForPosition(e->pos());
        setLinkClickPos(e->pos());
        mClickStart = !(e->modifiers() & Qt::ShiftModifier);
        if (!resolveHRef(cursor.charFormat().anchorHref()).isEmpty() && !(e->modifiers() & CAnyModifier)) {
            CodeEdit::mousePressEvent(e);
            return;
        }
        if (e->buttons() == Qt::LeftButton) {
            QTextCursor::MoveMode moveMode = mClickStart ? QTextCursor::MoveAnchor : QTextCursor::KeepAnchor;
            mMapper.setPosRelative(cursor.blockNumber(), mColumnOffset + cursor.positionInBlock(), moveMode);
            recalcWordUnderCursor();
            emit updatePosAndAnchor();
        }
    }
    CodeEdit::mousePressEvent(e);
    updateExtraSelections();
    // after clicking on a line that ends left of the view
    if (e->buttons() == Qt::LeftButton)
        emit positionedByMouse();
}

void TextViewEdit::mouseMoveEvent(QMouseEvent *e)
{
    if (mDragging && !e->buttons().testFlag(Qt::LeftButton))
        endDrag();
    if (mDragging && e->buttons() == Qt::LeftButton && !(e->modifiers() & CAnyModifier)) {
        mDragPos = e->pos();
        // the visible part of the viewport starts at mTopShift
        int y = mDragPos.y() - mTopShift;
        int x = mDragPos.x();
        int visibleHeight = viewport()->height() - mTopShift;
        mScrollDelta = y < 0 ? y : (y < visibleHeight ? 0 : y - visibleHeight);
        mHScrollDelta = x < 0 ? x : (x < viewport()->width() ? 0 : x - viewport()->width());
        if (mScrollDelta || mHScrollDelta) {
            // the timer repeats scrolling and extending the selection until the mouse is back or released
            int msec = autoScrollMs();
            if (!mScrollTimer.isActive())
                mScrollTimer.start(0);
            else if (mScrollTimer.remainingTime() > msec)
                mScrollTimer.start(msec);
        } else {
            mScrollTimer.stop();
            bool valid = mClickStart && (linkClickPos() - e->pos()).manhattanLength() < 4;
            if (valid) return;
            viewport()->setCursor((e->pos().x() < 0) ? Qt::ArrowCursor : Qt::IBeamCursor);
            mClickStart = false;
            QTextCursor cursor = cursorForPosition(e->pos());
            mMapper.setPosRelative(cursor.blockNumber(), mColumnOffset + cursor.positionInBlock(), QTextCursor::KeepAnchor);
            emit updatePosAndAnchor();
        }
    } else if (!mDragging && e->buttons() != Qt::NoButton) {
        // Fix jitter on horizontal touchpad scroll. Handle it as hover move only.
        QMouseEvent hover(e->type(), e->position(), e->scenePosition(), e->globalPosition(), Qt::NoButton,
                          Qt::NoButton, e->modifiers(), e->pointingDevice());
        CodeEdit::mouseMoveEvent(&hover);
    } else {
        CodeEdit::mouseMoveEvent(e);
    }
}

void TextViewEdit::mouseReleaseEvent(QMouseEvent *e)
{
    CodeEdit::mouseReleaseEvent(e);
    endDrag();
    // after drag-selecting to a line that ends left of the view
    if (e->button() == Qt::LeftButton)
        emit positionedByMouse();
}

void TextViewEdit::mouseDoubleClickEvent(QMouseEvent *event)
{
    QTextCursor cursor = cursorForPosition(event->pos());
    if (event->modifiers() & Qt::ControlModifier || mMapper.kind() != AbstractTextMapper::memoryMapper) {
        QTextCursor cur = textCursor();
        cur.movePosition(QTextCursor::StartOfWord);
        int from = cur.positionInBlock();
        cur.movePosition(QTextCursor::EndOfWord, QTextCursor::KeepAnchor);
        emit selectWord(cur.blockNumber(), mColumnOffset + from, mColumnOffset + cur.positionInBlock());
    } else {
        QRect rect = cursorRect(cursor);
        if (event->pos().x() - rect.right() < 3 && !resolveHRef(cursor.charFormat().anchorHref()).isEmpty()) return;
        emit findClosestLstRef(cursor);
    }
}

TextLinkType TextViewEdit::checkLinks(const QPoint &mousePos, bool greedy, QString *fName)
{
    TextLinkType res = linkNone;
    if (!marks() || marks()->isEmpty()) {
        QTextCursor cur = cursorForPositionCut(mousePos);
        if (!cur.charFormat().anchorHref().isEmpty()) {
            QString fileName = resolveHRef(cur.charFormat().anchorHref());
            res = (fileName.isEmpty()) ? linkMiss : linkMark;
            if (fName) *fName = fileName;
        }
    } else {
        res = CodeEdit::checkLinks(mousePos, greedy, fName);
    }
    return res;
}

//bool TextViewEdit::viewportEvent(QEvent *event)
//{
//    if (event->type() == QEvent::Resize) {
//        mResizeTimer.start();
//    }
//    return QAbstractScrollArea::viewportEvent(event);
//}

QList<int> TextViewEdit::toolTipLstNumbers(const QPoint &mousePos)
{
    QList<int> res = CodeEdit::toolTipLstNumbers(mousePos);
    if (res.isEmpty()) {
        QTextCursor cur = cursorForPositionCut(mousePos);
        if (cur.isNull()) return res;
        cur.setPosition(cur.block().position());
        if (cur.charFormat().anchorHref().length() > 4 && cur.charFormat().anchorHref().at(3) == ':') {
            bool ok = false;
            int lstNr = cur.charFormat().anchorHref().mid(4, cur.charFormat().anchorHref().length()-4).toInt(&ok);
            if (ok) res << lstNr;
        }
    }
    return res;
}

void TextViewEdit::paintEvent(QPaintEvent *e)
{
    AbstractEdit::paintEvent(e);
    if (showFolding())
        paintFoldBoxes(e);
}

// ------------------------------------------------------------------------------------------------ folding
// The document only holds the visible part of the log, the folding state is provided by the MemoryMapper.
// The line numbers of these functions are local (the block numbers of the document). In debug mode each log line
// is shown in two blocks (raw and parsed), the fold of a header is shown at the parsed block.

MemoryMapper *TextViewEdit::memoryMapper() const
{
    if (mMapper.kind() != AbstractTextMapper::memoryMapper) return nullptr;
    return static_cast<MemoryMapper*>(&mMapper);
}

int TextViewEdit::logLine(int localLine) const
{
    return mMapper.visibleTopLine() + (mMapper.debugMode() ? localLine / 2 : localLine);
}

int TextViewEdit::localLine(int logLine, bool lastBlock) const
{
    int local = logLine - mMapper.visibleTopLine();
    if (!mMapper.debugMode()) return local;
    return local * 2 + (lastBlock ? 1 : 0);
}

bool TextViewEdit::showFolding() const
{
    return mMapper.kind() == AbstractTextMapper::memoryMapper;
}

QColor TextViewEdit::foldRangeColor(int line) const
{
    // the lines of a foldable section are always marked: 40% of the hover color over the background
    MemoryMapper *mm = memoryMapper();
    if (!mm || mm->foldHeaderOf(logLine(line)) < 0) return QColor();
    const float ratio = 0.4f;
    QColor fold = toColor(Theme::Edit_linenrAreaFoldBg);
    QColor back = toColor(Theme::Edit_linenrAreaBg);
    return QColor::fromRgbF(fold.redF() * ratio + back.redF() * (1.f - ratio),
                            fold.greenF() * ratio + back.greenF() * (1.f - ratio),
                            fold.blueF() * ratio + back.blueF() * (1.f - ratio));
}

int TextViewEdit::lineNumberAreaWidth()
{
    // without line numbers the base only reserves space for the marks
    int res = CodeEdit::lineNumberAreaWidth();
    if (showFolding())
        res += iconSize() + (res ? 0 : 3);
    return res;
}

int TextViewEdit::foldState(int line, bool &folded, int *start, QString *closingSymbol) const
{
    folded = false;
    if (start) *start = -1;
    MemoryMapper *mm = memoryMapper();
    if (!mm) return 0;
    int res = 0;
    MemoryMapper::FoldInfo fold;
    if (localLine(logLine(line), true) == line) {  // in debug mode only the parsed block shows the fold
        fold = mm->foldAt(logLine(line));
        if (!fold.isValid() && logLine(line) == mMapper.visibleTopLine())
            fold = mm->foldAt(mm->foldHeaderOf(logLine(line)));
    }
    if (fold.isValid()) {
        folded = fold.folded;
        if (start) *start = 0;
        if (closingSymbol)
            *closingSymbol = QString("%1 output: %2 line%3").arg(fold.title).arg(fold.lineCount)
                                                             .arg(fold.lineCount == 1 ? "" : "s");
        res = folded ? 2 : 1;
    }
    const LinePair &mark = foldMark();
    if (mark.pos >= 0 && mark.pos <= mark.match && line >= mark.pos && line <= mark.match)
        res += 3;
    return res;
}

LinePair TextViewEdit::findFoldBlock(int line, bool onlyThisLine) const
{
    MemoryMapper *mm = memoryMapper();
    if (!mm || line < 0) return LinePair();
    int header = mm->foldHeaderOf(logLine(line));
    if (onlyThisLine && header != logLine(line) && logLine(line) != mMapper.visibleTopLine()) return LinePair();
    MemoryMapper::FoldInfo fold = mm->foldAt(header);
    if (!fold.isValid()) return LinePair();
    return LinePair(qMax(0, localLine(fold.header)), localLine(fold.last, true), true);
}

QTextBlock TextViewEdit::findFoldStart(QTextBlock block) const
{
    MemoryMapper *mm = memoryMapper();
    if (!mm || !block.isValid()) return QTextBlock();
    int header = mm->foldHeaderOf(logLine(block.blockNumber()));
    if (header < 0) return QTextBlock();
    // the header is above the visible part: the first line stands for it
    if (header < mMapper.visibleTopLine()) return document()->firstBlock();
    return document()->findBlockByNumber(localLine(header, true));
}

bool TextViewEdit::toggleFolding(QTextBlock block)
{
    MemoryMapper *mm = memoryMapper();
    if (!mm || !block.isValid()) return false;
    int header = mm->foldHeaderOf(logLine(block.blockNumber()));
    if (header < 0 || !mm->toggleFold(header)) return false;
    const int top = mMapper.visibleTopLine();
    FoldTopRestore restore = mFoldTopRestore;
    mFoldTopRestore = FoldTopRestore();
    if (mm->foldAt(header).folded) {
        // a section folded from below its header: show the folded header at the top
        if (header < top) {
            mMapper.setVisibleTopLine(header);
            mFoldTopRestore.header = header;
            mFoldTopRestore.topBefore = top;
        }
    } else if (restore.header == header && restore.topAfter == top) {
        // unfolded without scrolling in between: back to the top line before folding
        mMapper.setVisibleTopLine(restore.topBefore);
    }
    clearFoldMark();
    emit foldingChanged();
    if (mFoldTopRestore.header >= 0)
        mFoldTopRestore.topAfter = mMapper.visibleTopLine();
    return true;
}

void TextViewEdit::foldAll(bool onlyDCO)
{
    MemoryMapper *mm = memoryMapper();
    if (!mm || onlyDCO) return;
    mFoldTopRestore = FoldTopRestore();
    mm->collapseAll(true);
    clearFoldMark();
    emit foldingChanged();
}

void TextViewEdit::unfoldAll()
{
    MemoryMapper *mm = memoryMapper();
    if (!mm) return;
    mFoldTopRestore = FoldTopRestore();
    mm->collapseAll(false);
    clearFoldMark();
    emit foldingChanged();
}

QString TextViewEdit::getToolTipText(const QPoint &pos)
{
    QString res = AbstractEdit::getToolTipText(pos);
    if (!res.isEmpty()) return res;
    QString fileName;
    checkLinks(pos, true, &fileName);
    if (!fileName.isEmpty()) {
        fileName = QDir::toNativeSeparators(fileName);
        fileName = "<p style='white-space:pre'>"+fileName;
    }
    return fileName;
}

int TextViewEdit::topVisibleLine()
{
    return mMapper.visibleTopLine();
}

} // namespace studio
} // namespace gams
