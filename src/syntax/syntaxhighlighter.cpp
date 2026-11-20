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
#include "syntaxhighlighter.h"
#include "syntaxworker.h"
#include "blockdata.h"
#include "settings.h"
#include <QThread>
#include <QTextLayout>
#include <QTextCursor>
#include <climits>

namespace gams {
namespace studio {
namespace syntax {

namespace {

/// One thread is shared by the workers of all highlighters. The workers process their lines in chunks, so a
/// large document doesn't block the highlighting of the others.
QThread *sSyntaxThread = nullptr;
int sSyntaxThreadUsers = 0;

QThread *acquireSyntaxThread()
{
    if (!sSyntaxThread) {
        sSyntaxThread = new QThread();
        sSyntaxThread->setObjectName("SyntaxHighlighter");
        sSyntaxThread->start(QThread::LowPriority);
    }
    ++sSyntaxThreadUsers;
    return sSyntaxThread;
}

void releaseSyntaxThread()
{
    if (--sSyntaxThreadUsers > 0 || !sSyntaxThread) return;
    sSyntaxThread->quit();
    sSyntaxThread->wait();
    delete sSyntaxThread;
    sSyntaxThread = nullptr;
}

} // namespace

const QHash<SyntaxKind, Theme::ColorSlot> SyntaxHighlighter::cKindColor = {
    {SyntaxKind::Standard, Theme::Syntax_undefined},
    {SyntaxKind::Dco, Theme::Syntax_dco},
    {SyntaxKind::DcoBody, Theme::Syntax_dcoBody},
    {SyntaxKind::DcoComment, Theme::Syntax_comment},
    {SyntaxKind::Title, Theme::Syntax_title},
    {SyntaxKind::IgnoredHead, Theme::Syntax_dcoBody},
    {SyntaxKind::SubDCO, Theme::Syntax_dco},
    {SyntaxKind::Formula, Theme::Syntax_formula},
    {SyntaxKind::PutFormula, Theme::Syntax_formula},
    {SyntaxKind::SolveBody, Theme::Syntax_neutral},
    {SyntaxKind::OptionBody, Theme::Syntax_neutral},
    {SyntaxKind::ExecuteBody, Theme::Syntax_neutral},
    {SyntaxKind::SystemRunAttrib, Theme::Syntax_embedded},
    {SyntaxKind::SystemCompileAttrib, Theme::Syntax_embedded},
    {SyntaxKind::SystemCompileAttribR, Theme::Syntax_embedded},
    {SyntaxKind::UserCompileAttrib, Theme::Syntax_embedded},
    {SyntaxKind::Assignment, Theme::Syntax_formula},
    {SyntaxKind::String, Theme::Syntax_assignLabel},
    {SyntaxKind::CommentLine, Theme::Syntax_comment},
    {SyntaxKind::CommentBlock, Theme::Syntax_comment},
    {SyntaxKind::CommentEndline, Theme::Syntax_comment},
    {SyntaxKind::IgnoredBlock, Theme::Syntax_neutral},
    {SyntaxKind::AbortKey, Theme::Syntax_keyword},
    {SyntaxKind::ExecuteKey, Theme::Syntax_keyword},
    {SyntaxKind::ExecuteToolKey, Theme::Syntax_keyword},
    {SyntaxKind::SolveKey, Theme::Syntax_keyword},
    {SyntaxKind::OptionKey, Theme::Syntax_keyword},
    {SyntaxKind::Semicolon, Theme::Syntax_neutral},
    {SyntaxKind::CommaIdent, Theme::Syntax_neutral},
    {SyntaxKind::Reserved, Theme::Syntax_keyword},
    {SyntaxKind::Abort, Theme::Syntax_keyword},
    {SyntaxKind::Execute, Theme::Syntax_keyword},
    {SyntaxKind::ExecuteTool, Theme::Syntax_keyword},
    {SyntaxKind::Solve, Theme::Syntax_keyword},
    {SyntaxKind::Option, Theme::Syntax_keyword},
    {SyntaxKind::Put, Theme::Syntax_keyword},
    {SyntaxKind::Embedded, Theme::Syntax_keyword},
    {SyntaxKind::EmbeddedEnd, Theme::Syntax_keyword},
    {SyntaxKind::EmbeddedBody, Theme::Syntax_embedded},
    {SyntaxKind::DeclarationSetType, Theme::Syntax_declaration},
    {SyntaxKind::DeclarationVariableType, Theme::Syntax_declaration},
    {SyntaxKind::Declaration, Theme::Syntax_declaration},
    {SyntaxKind::Identifier, Theme::Syntax_identifier},
    {SyntaxKind::IdentifierDim, Theme::Syntax_identifier},
    {SyntaxKind::IdentifierDimEnd, Theme::Syntax_identifier},
    {SyntaxKind::IdentifierDescription, Theme::Syntax_description},
    {SyntaxKind::IdentifierAssignment, Theme::Syntax_assignLabel},
    {SyntaxKind::AssignmentLabel, Theme::Syntax_assignLabel},
    {SyntaxKind::AssignmentValue, Theme::Syntax_assignValue},
    {SyntaxKind::IdentifierAssignmentEnd, Theme::Syntax_assignLabel},
    {SyntaxKind::AssignmentSystemData, Theme::Syntax_assignLabel},
    {SyntaxKind::IdentifierTableAssignmentColHead, Theme::Syntax_tableHeader},
    {SyntaxKind::IdentifierTableAssignmentRowHead, Theme::Syntax_tableHeader},
    {SyntaxKind::IdentifierTableAssignmentRow, Theme::Syntax_assignValue},
};

const QMap<Theme::ColorSlot, Theme::ColorSlot> SyntaxHighlighter::cForeToBackground = {
    {Theme::Syntax_assignLabel, Theme::Syntax_assignLabel_bg},
    {Theme::Syntax_assignValue, Theme::Syntax_assignValue_bg},
    {Theme::Syntax_comment, Theme::Syntax_comment_bg},
    {Theme::Syntax_dco, Theme::Syntax_dco_bg},
    {Theme::Syntax_dcoBody, Theme::Syntax_dcoBody_bg},
    {Theme::Syntax_declaration, Theme::Syntax_declaration_bg},
    {Theme::Syntax_description, Theme::Syntax_description_bg},
    {Theme::Syntax_embedded, Theme::Syntax_embedded_bg},
    {Theme::Syntax_identifier, Theme::Syntax_identifier_bg},
    {Theme::Syntax_keyword, Theme::Syntax_keyword_bg},
    {Theme::Syntax_tableHeader, Theme::Syntax_tableHeader_bg},
};

SyntaxHighlighter::SyntaxHighlighter(QTextDocument *doc)
    : QObject(doc)
{
    initFormats();
    if (Settings *settings = Settings::settings()) {
        setMaxLines(settings->toInt(skEdHighlightMaxLines));
        mMaxLineLength = settings->toInt(skEdHighlightBound);
    }

    mWorker = new SyntaxWorker();
    mWorker->moveToThread(acquireSyntaxThread());
    connect(mWorker, &SyntaxWorker::linesHighlighted, this, &SyntaxHighlighter::linesHighlighted, Qt::QueuedConnection);
    connect(mWorker, &SyntaxWorker::idle, this, &SyntaxHighlighter::workerIdle, Qt::QueuedConnection);
    toWorker([rev = mRevision, max = mMaxLines, len = mMaxLineLength](SyntaxWorker *w) { w->setLimits(rev, max, len); });

    setDocument(doc);
}

SyntaxHighlighter::~SyntaxHighlighter()
{
    mDoc = nullptr;
    disconnect(mWorker, nullptr, this, nullptr);
    SyntaxWorker *worker = mWorker;
    mWorker = nullptr;
    // waits until the worker finished its current chunk
    QMetaObject::invokeMethod(worker, [worker]() { delete worker; }, Qt::BlockingQueuedConnection);
    releaseSyntaxThread();
}

template<typename Func>
void SyntaxHighlighter::toWorker(Func &&func)
{
    if (!mWorker) return;
    SyntaxWorker *worker = mWorker;
    QMetaObject::invokeMethod(worker, [worker, func = std::forward<Func>(func)]() { func(worker); },
                              Qt::QueuedConnection);
}

void SyntaxHighlighter::connectDocument(bool connect)
{
    if (!mDoc) return;
    if (connect)
        QObject::connect(mDoc, &QTextDocument::contentsChange, this, &SyntaxHighlighter::contentsChange,
                         Qt::UniqueConnection);
    else
        QObject::disconnect(mDoc, &QTextDocument::contentsChange, this, &SyntaxHighlighter::contentsChange);
}

void SyntaxHighlighter::setDocument(QTextDocument *doc, bool wipe)
{
    if (mDoc) {
        connectDocument(false);
        if (wipe) {
            QTextCursor cursor(mDoc);
            cursor.beginEditBlock();
            for (QTextBlock block = mDoc->begin(); block.isValid(); block = block.next())
                block.layout()->clearFormats();
            cursor.endEditBlock();
        }
    }
    mDoc = doc;
    if (mDoc && !mPaused) {
        connectDocument(true);
        resync();
    } else {
        mLines.clear();
        mEditLog.clear();
        ++mRevision;
        toWorker([rev = mRevision](SyntaxWorker *w) { w->setText(rev, QStringList()); });
    }
}

QTextDocument *SyntaxHighlighter::document() const
{
    return mDoc;
}

void SyntaxHighlighter::pause()
{
    if (!mDoc) return;
    connectDocument(false);
    mPaused = true;
}

void SyntaxHighlighter::resume()
{
    if (!mDoc) return;
    mPaused = false;
    connectDocument(true);
    resync();
    rehighlight();
}

void SyntaxHighlighter::resync()
{
    if (!mDoc) return;
    QStringList lines;
    lines.reserve(mDoc->blockCount());
    for (QTextBlock block = mDoc->begin(); block.isValid(); block = block.next())
        lines << block.text();
    mLines = QList<LineSyntaxPtr>(lines.size());
    ++mRevision;
    mEditLog << LineEdit{mRevision, 0, INT_MAX, int(lines.size())};
    mIdle = false;
    toWorker([rev = mRevision, lines](SyntaxWorker *w) { w->setText(rev, lines); });
}

int SyntaxHighlighter::maxLines() const
{
    return mMaxLines;
}

bool SyntaxHighlighter::setMaxLines(int newMaxLines)
{
    if (newMaxLines < 0) newMaxLines = -1;
    if (newMaxLines == mMaxLines) return false;
    mMaxLines = newMaxLines;
    return true;
}

void SyntaxHighlighter::rehighlight()
{
    if (Settings *settings = Settings::settings()) {
        setMaxLines(settings->toInt(skEdHighlightMaxLines));
        mMaxLineLength = settings->toInt(skEdHighlightBound);
    }
    if (!mCompleted) mCompletePending = true;
    mIdle = false;
    // a new revision ensures that an idle signal of a former revision isn't taken as completion
    ++mRevision;
    toWorker([rev = mRevision, max = mMaxLines, len = mMaxLineLength](SyntaxWorker *w) { w->setLimits(rev, max, len); });
}

void SyntaxHighlighter::rehighlightBlock(const QTextBlock &block)
{
    if (!block.isValid() || block.document() != mDoc) return;
    // repaint immediately (e.g. used by TextMarks), the syntax only changes if the worker reports a difference
    mDoc->markContentsDirty(block.position(), block.length());
    mIdle = false;
    toWorker([line = block.blockNumber()](SyntaxWorker *w) { w->rehighlight(line, line); });
}

void SyntaxHighlighter::initFormats()
{
    mFormats.clear();
    for (auto it = cKindColor.constBegin(); it != cKindColor.constEnd(); ++it) {
        const Theme::ColorSlot slot = it.value();
        QTextCharFormat format;
        if (cForeToBackground.contains(slot)) {
            QColor bkColor = Theme::color(cForeToBackground.value(slot));
            if (bkColor != Theme::CAutoBackground)
                format.setBackground(bkColor);
        }
        format.setProperty(QTextFormat::UserProperty, int(it.key()));
        QColor color = toColor(slot);
        format.setForeground(color.isValid() ? color : QColor(Qt::black));
        format.setFontWeight(Theme::hasFlag(slot, Theme::fBold) ? QFont::Bold : QFont::Normal);
        format.setFontItalic(Theme::hasFlag(slot, Theme::fItalic));
        mFormats.insert(it.key(), format);
    }
    mErrorFormat = QTextCharFormat();
    mErrorFormat.setUnderlineColor(Theme::color(Theme::Normal_Red));
    mErrorFormat.setUnderlineStyle(QTextCharFormat::WaveUnderline);
}

bool SyntaxHighlighter::reloadColors()
{
    const QHash<SyntaxKind, QTextCharFormat> oldFormats = mFormats;
    const QTextCharFormat oldError = mErrorFormat;
    initFormats();
    if (oldFormats == mFormats && oldError == mErrorFormat)
        return false;
    // re-apply the known syntax with the new formats
    if (mDoc) {
        mApplying = true;
        int line = 0;
        for (QTextBlock block = mDoc->begin(); block.isValid() && line < mLines.size(); block = block.next(), ++line) {
            if (const LineSyntaxPtr &syntax = mLines.at(line))
                applySyntax(block, *syntax);
        }
        mApplying = false;
    }
    return true;
}

void SyntaxHighlighter::contentsChange(int from, int charsRemoved, int charsAdded)
{
    Q_UNUSED(charsRemoved)
    if (!mDoc || mApplying || mPaused) return;
    QTextBlock fromBlock = mDoc->findBlock(from);
    if (!fromBlock.isValid()) fromBlock = mDoc->lastBlock();
    QTextBlock toBlock = mDoc->findBlock(from + charsAdded);
    if (!toBlock.isValid()) toBlock = mDoc->lastBlock();

    const int fromLine = fromBlock.blockNumber();
    const int added = toBlock.blockNumber() - fromLine + 1;
    const int newCount = mDoc->blockCount();
    const int oldCount = int(mLines.size());
    const int removed = added - (newCount - oldCount);
    if (removed < 0 || fromLine + removed > oldCount) {
        // the line list is out of sync with the document
        resync();
        return;
    }

    QStringList newLines;
    newLines.reserve(added);
    for (QTextBlock block = fromBlock; block.isValid(); block = block.next()) {
        newLines << block.text();
        if (block == toBlock) break;
    }

    // all touched lines are pending until the worker reports them
    mLines.remove(fromLine, removed);
    mLines.insert(fromLine, added, LineSyntaxPtr());

    ++mRevision;
    mEditLog << LineEdit{mRevision, fromLine, removed, added};
    mIdle = false;
    toWorker([rev = mRevision, fromLine, removed, newLines](SyntaxWorker *w) {
        w->editLines(rev, fromLine, removed, newLines);
    });
}

int SyntaxHighlighter::mapLine(int line, int revision) const
{
    for (const LineEdit &edit : mEditLog) {
        if (edit.revision <= revision || line < edit.fromLine) continue;
        if (line - edit.fromLine < edit.removed) return -1; // the line has been replaced
        line += edit.added - edit.removed;
    }
    return line;
}

void SyntaxHighlighter::pruneEditLog(int revision)
{
    // the results of the worker arrive in order, so older revisions won't be reported anymore
    while (!mEditLog.isEmpty() && mEditLog.first().revision <= revision)
        mEditLog.removeFirst();
}

void SyntaxHighlighter::linesHighlighted(int revision, int fromLine, const QList<LineSyntaxPtr> &lines)
{
    if (!mDoc || mPaused) return;
    mApplying = true;
    QTextBlock block;
    int blockLine = -2;
    for (int i = 0; i < lines.size(); ++i) {
        const int line = mapLine(fromLine + i, revision);
        if (line < 0 || line >= mLines.size()) continue;
        const LineSyntaxPtr &current = mLines.at(line);
        if (current && current->revision > revision) continue;  // a newer result is already known
        mLines[line] = lines.at(i);
        block = (line == blockLine + 1 && block.isValid()) ? block.next() : mDoc->findBlockByNumber(line);
        blockLine = line;
        applySyntax(block, *lines.at(i));
    }
    mApplying = false;
    pruneEditLog(revision);
}

void SyntaxHighlighter::workerIdle(int revision)
{
    pruneEditLog(revision);
    if (revision != mRevision || mPaused) return;
    mIdle = true;
    emit idle();
    if (mCompletePending) {
        mCompletePending = false;
        mCompleted = true;
        emit completed();
    }
}

void SyntaxHighlighter::applySyntax(const QTextBlock &block, const LineSyntax &syntax)
{
    if (!block.isValid()) return;

    // apply the formats (based on QSyntaxHighlighterPrivate::applyFormatChanges)
    QTextLayout *layout = block.layout();
    const QList<QTextLayout::FormatRange> oldRanges = layout->formats();
    QList<QTextLayout::FormatRange> ranges;
    const int preeditAreaStart = layout->preeditAreaPosition();
    const int preeditAreaLength = int(layout->preeditAreaText().length());
    if (preeditAreaLength != 0) {
        for (const QTextLayout::FormatRange &range : oldRanges) {
            if (range.start >= preeditAreaStart && range.start + range.length <= preeditAreaStart + preeditAreaLength)
                ranges << range;
        }
    }
    for (const SyntaxRange &sr : syntax.ranges) {
        QTextLayout::FormatRange range;
        range.start = sr.start;
        range.length = sr.length;
        range.format = sr.error ? mErrorFormat : mFormats.value(sr.kind);
        if (preeditAreaLength != 0) {
            if (range.start >= preeditAreaStart)
                range.start += preeditAreaLength;
            else if (range.start + range.length >= preeditAreaStart)
                range.length += preeditAreaLength;
        }
        ranges << range;
    }
    if (ranges != oldRanges) {
        layout->setFormats(ranges);
        mDoc->markContentsDirty(block.position(), block.length());
    }

    // apply the nesting data
    if (syntax.state != LineSyntax::Highlighted) return;
    BlockData *blockData = BlockData::fromTextBlock(block);
    if (!blockData) {
        blockData = new BlockData();
        QTextBlock(block).setUserData(blockData);
    }
    if (blockData->foldCount()) {
        const QList<ParenthesesPos> blockPars = blockData->parentheses();
        const QList<ParenthesesPos> newPars = syntax.nesting.parentheses();
        bool same = (newPars.size() == blockPars.size());
        for (int i = 0; i < newPars.size() && same; ++i)
            same = (newPars.at(i).character == blockPars.at(i).character);
        if (!same) emit needUnfold(block);
    }
    blockData->setParentheses(syntax.nesting);
}

LineSyntaxPtr SyntaxHighlighter::lineSyntax(int line) const
{
    if (line < 0 || line >= mLines.size()) return LineSyntaxPtr();
    return mLines.at(line);
}

LineSyntaxPtr SyntaxHighlighter::currentLineSyntax(int line)
{
    if (!mDoc || line < 0 || line >= mLines.size()) return LineSyntaxPtr();
    if (mLines.at(line) || mPaused || !mWorker) return mLines.at(line);

    // All changes have been posted to the worker before, so it has the same lines as the document
    LineSyntaxPtr res;
    SyntaxWorker *worker = mWorker;
    QMetaObject::invokeMethod(worker, [worker, line, &res]() { res = worker->syntaxOfLine(line); },
                              Qt::BlockingQueuedConnection);
    if (res) {
        mLines[line] = res;
        mApplying = true;
        applySyntax(mDoc->findBlockByNumber(line), *res);
        mApplying = false;
    }
    return res;
}

void SyntaxHighlighter::syntaxKind(int position, int &intKind, int &flavor)
{
    intKind = 0;
    flavor = 0;
    if (!mDoc) return;
    QTextBlock block = mDoc->findBlock(position);
    if (!block.isValid()) return;
    if (LineSyntaxPtr syntax = currentLineSyntax(block.blockNumber()))
        intKind = syntax->kindAt(position - block.position(), &flavor);
}

void SyntaxHighlighter::scanSyntax(const QTextBlock &block, QMap<int, QPair<int, int> > &blockSyntax, int pos)
{
    Q_UNUSED(pos)
    blockSyntax.clear();
    if (!block.isValid() || block.document() != mDoc) return;
    if (LineSyntaxPtr syntax = currentLineSyntax(block.blockNumber()))
        blockSyntax = syntax->blockSyntaxMap();
}

void SyntaxHighlighter::syntaxDocAt(const QTextBlock &block, int pos, QStringList &syntaxDoc)
{
    syntaxDoc.clear();
    if (!block.isValid() || block.document() != mDoc) return;
    if (LineSyntaxPtr syntax = currentLineSyntax(block.blockNumber()))
        syntaxDoc = syntax->docAt(pos);
}

void SyntaxHighlighter::syntaxFlagData(const QTextBlock &block, SyntaxFlag flag, QString &value)
{
    if (!block.isValid() || block.document() != mDoc) return;
    LineSyntaxPtr syntax = currentLineSyntax(block.blockNumber());
    if (syntax && syntax->hasFlags)
        value = syntax->flags.value(flag);
}

} // namespace syntax
} // namespace studio
} // namespace gams
