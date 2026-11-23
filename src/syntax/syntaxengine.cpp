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
#include "syntaxengine.h"
#include "syntaxdeclaration.h"
#include "syntaxidentifier.h"
#include "syntaxdata.h"
#include "logger.h"
#include "exception.h"

#include <QPoint>

#ifndef SYNTAXDEBUG
//#define SYNTAXDEBUG
#endif

#ifndef TDEB
#define TDEB(check, text) if (check) syntaxDebug(text);
#endif

namespace gams {
namespace studio {
namespace syntax {

// ----------------------------------------------------------------------------------------------------------
// LineSyntax
// ----------------------------------------------------------------------------------------------------------

int LineSyntax::kindAt(int pos, int *flavor) const
{
    for (const SyntaxPart &part : parts) {
        if (pos <= part.end) {
            if (flavor) *flavor = part.flavor;
            return int(part.kind);
        }
    }
    if (flavor) *flavor = 0;
    return 0;
}

QMap<int, QPair<int, int> > LineSyntax::blockSyntaxMap() const
{
    QMap<int, QPair<int, int>> res;
    for (const QPair<int, QPair<int,int>> &entry : blockSyntax)
        res.insert(entry.first, entry.second);
    return res;
}

QStringList LineSyntax::docAt(int pos) const
{
    QStringList res;
    for (const SyntaxDoc &doc : docs) {
        if (doc.start <= pos && doc.end >= pos)
            res = doc.doc;
    }
    return res;
}

// ----------------------------------------------------------------------------------------------------------
// SyntaxEngine
// ----------------------------------------------------------------------------------------------------------

SyntaxEngine::SyntaxEngine()
{
    // TODO(JM) Check what additional kinds belong here too (kinds that won't be passed to the next line)
    mSingleLineKinds << SyntaxKind::Dco << SyntaxKind::DcoBody << SyntaxKind::SubDCO << SyntaxKind::Title
                     << SyntaxKind::CommentEndline << SyntaxKind::CommentLine << SyntaxKind::String
                     << SyntaxKind::SystemRunAttrib << SyntaxKind::SystemCompileAttrib << SyntaxKind::SystemCompileAttribR
                     << SyntaxKind::UserCompileAttrib;

    mPostKindBlocker << SyntaxKind::CommentLine << SyntaxKind::CommentBlock << SyntaxKind::CommentEndline
                     << SyntaxKind::CommentInline;

    SharedSyntaxData *d = new SharedSyntaxData();
    mSharedData = d;

    // The color slot of each kind is assigned in the GUI thread (see SyntaxHighlighter)
    initKind(new SyntaxStandard(d));
    addCode(BlockCode(SyntaxKind::Standard, 0), SyntaxFlags(), 0);
    initKind(new SyntaxDco(d));
    initKind(new SyntaxDcoBody(SyntaxKind::DcoBody, d));
    initKind(new SyntaxDcoBody(SyntaxKind::DcoComment, d));
    initKind(new SyntaxDcoBody(SyntaxKind::Title, d));
    initKind(new SyntaxDcoBody(SyntaxKind::IgnoredHead, d));
    initKind(new SyntaxSubDCO(d));

    initKind(new SyntaxFormula(SyntaxKind::Formula, d));
    initKind(new SyntaxFormula(SyntaxKind::PutFormula, d));
    initKind(new SyntaxFormula(SyntaxKind::SolveBody, d));
    initKind(new SyntaxFormula(SyntaxKind::OptionBody, d));
    initKind(new SyntaxFormula(SyntaxKind::ExecuteBody, d));

    initKind(new SyntaxSimpleKeyword(SyntaxKind::SystemRunAttrib, d));
    initKind(new SyntaxSimpleKeyword(SyntaxKind::SystemCompileAttrib, d));
    initKind(new SyntaxSimpleKeyword(SyntaxKind::SystemCompileAttribR, d));
    initKind(new SyntaxSimpleWord(d));

    initKind(new SyntaxAssign(d));
    initKind(new SyntaxQuoted(SyntaxKind::String, d));
    initKind(new SyntaxCommentLine(d));
    initKind(new SyntaxUniformBlock(SyntaxKind::CommentBlock, d));
    initKind(new SyntaxCommentEndline(d));
    initKind(new SyntaxUniformBlock(SyntaxKind::IgnoredBlock, d));

    initKind(new SyntaxReserved(SyntaxKind::AbortKey, d));
    initKind(new SyntaxReserved(SyntaxKind::ExecuteKey, d));
    initKind(new SyntaxReserved(SyntaxKind::ExecuteToolKey, d));
    initKind(new SyntaxSubsetKey(SyntaxKind::SolveKey, d));
    initKind(new SyntaxSubsetKey(SyntaxKind::OptionKey, d));
    initKind(new SyntaxDelimiter(SyntaxKind::Semicolon, d));
    initKind(new SyntaxDelimiter(SyntaxKind::CommaIdent, d));

    initKind(new SyntaxReserved(SyntaxKind::Reserved, d));
    initKind(new SyntaxReserved(SyntaxKind::Abort, d));
    initKind(new SyntaxReserved(SyntaxKind::Execute, d));
    initKind(new SyntaxReserved(SyntaxKind::ExecuteTool, d));
    initKind(new SyntaxReserved(SyntaxKind::Solve, d));
    initKind(new SyntaxReserved(SyntaxKind::Option, d));
    initKind(new SyntaxReserved(SyntaxKind::Put, d));
    initKind(new SyntaxEmbedded(SyntaxKind::Embedded, d));
    initKind(new SyntaxEmbedded(SyntaxKind::EmbeddedEnd, d));
    initKind(new SyntaxEmbeddedBody(d));
    initKind(new SyntaxPreDeclaration(SyntaxKind::DeclarationSetType, d));
    initKind(new SyntaxPreDeclaration(SyntaxKind::DeclarationVariableType, d));
    initKind(new SyntaxDeclaration(d));

    initKind(new SyntaxIdentifier(d));
    initKind(new SyntaxIdentifierDim(d));
    initKind(new SyntaxIdentifierDimEnd(d));
    initKind(new SyntaxIdentDescript(d));
    initKind(new SyntaxIdentAssign(SyntaxKind::IdentifierAssignment, d));
    initKind(new AssignmentLabel(d));
    initKind(new AssignmentValue(d));
    initKind(new SyntaxIdentAssign(SyntaxKind::IdentifierAssignmentEnd, d));
    initKind(new AssignmentSystemData(d));

    initKind(new SyntaxTableAssign(SyntaxKind::IdentifierTableAssignmentColHead, d));
    initKind(new SyntaxTableAssign(SyntaxKind::IdentifierTableAssignmentRowHead, d));
    initKind(new SyntaxTableAssign(SyntaxKind::IdentifierTableAssignmentRow, d));

    mPostSyntax << mKinds.value(SyntaxKind::SystemCompileAttrib)  << mKinds.value(SyntaxKind::SystemCompileAttribR)
                << mKinds.value(SyntaxKind::UserCompileAttrib);

    if (!d->isValid()) {
        EXCEPT() << "ERROR: Incomplete SharedSyntaxData";
    }
    initStatementKeywords();
}

void SyntaxEngine::initStatementKeywords()
{
    // Kinds for keywords that implicitly end the previous statement if they are the first word of a line
    mImplicitEndKinds << SyntaxKind::Identifier << SyntaxKind::IdentifierDimEnd << SyntaxKind::IdentifierDescription
                      << SyntaxKind::IdentifierAssignmentEnd << SyntaxKind::IdentifierTableAssignmentColHead
                      << SyntaxKind::IdentifierTableAssignmentRowHead << SyntaxKind::IdentifierTableAssignmentRow;

    const QList<QList<QPair<QString, QString>>> lists {
        SyntaxData::declaration(), SyntaxData::declaration4Set(), SyntaxData::declaration4Var(),
        SyntaxData::keySolve(), SyntaxData::keyOption(), SyntaxData::keyExecute(), SyntaxData::keyPut(),
        SyntaxData::embedded()
    };
    for (const QList<QPair<QString, QString>> &list : lists)
        for (const QPair<QString, QString> &entry : list)
            mStatementKeywords << entry.first.toLower();
    // the reserved words that start a statement (the others are part of expressions)
    static const QStringList cStatementReserved {
        "abort", "break", "continue", "display", "executeTool", "execute_load", "execute_loaddc",
        "execute_loadhandle", "execute_loadpoint", "execute_unload", "execute_unloaddi", "execute_unloadidx",
        "for", "if", "loop", "repeat", "while"
    };
    for (const QString &word : cStatementReserved)
        mStatementKeywords << word.toLower();
}

/// \brief Checks if the statement of the given kind is implicitly ended by a statement keyword at the next word.
/// \return the start of the keyword or -1.
int SyntaxEngine::startOfNextStatement(SyntaxKind kind, const QString &text, int index) const
{
    if (!mImplicitEndKinds.contains(kind)) return -1;
    int start = index;
    while (start < text.length() && (text.at(start) == ' ' || text.at(start) == '\t'))
        ++start;
    // - A keyword only counts as first word of the next line
    // - Inside of a table only the first word of a line is checked to keep the row data untouched.
    if (index > 0 && (kind == SyntaxKind::Identifier || kind == SyntaxKind::IdentifierDimEnd
                      || kind == SyntaxKind::IdentifierTableAssignmentColHead
                      || kind == SyntaxKind::IdentifierTableAssignmentRowHead
                      || kind == SyntaxKind::IdentifierTableAssignmentRow)) {
        for (int i = 0; i < index; ++i)
            if (text.at(i) != ' ' && text.at(i) != '\t') return -1;
    }
    auto isWordChar = [](QChar c) { return c.isLetterOrNumber() || c == '_'; };
    if (start >= text.length() || !text.at(start).isLetter()) return -1;
    if (start > 0 && (isWordChar(text.at(start-1)) || text.at(start-1) == '.')) return -1;
    int end = start;
    while (end < text.length() && isWordChar(text.at(end)))
        ++end;
    return mStatementKeywords.contains(text.mid(start, end - start).toLower()) ? start : -1;
}

SyntaxEngine::~SyntaxEngine()
{
    qDeleteAll(mKinds);
    mKinds.clear();
    delete mSharedData;
}

void SyntaxEngine::initKind(SyntaxAbstract *syntax)
{
    mKinds.insert(syntax->kind(), syntax);
}

namespace {

/// Collects the syntax kind of each character and compresses them to non-overlapping SyntaxRanges.
/// A later assignment overwrites a former one (same behavior as QSyntaxHighlighter::setFormat).
class RangeCollector
{
    static constexpr int cNone = -1;
    QList<int> mCodes;
public:
    explicit RangeCollector(int length) : mCodes(length, cNone) {}
    void set(int start, int count, SyntaxKind kind, bool error) {
        if (start < 0 || start >= mCodes.size()) return;
        const int code = (int(kind) << 1) | (error ? 1 : 0);
        const int end = qMin(start + count, int(mCodes.size()));
        for (int i = start; i < end; ++i)
            mCodes[i] = code;
    }
    QList<SyntaxRange> ranges() const {
        QList<SyntaxRange> res;
        int i = 0;
        while (i < mCodes.size()) {
            const int code = mCodes.at(i);
            int end = i + 1;
            while (end < mCodes.size() && mCodes.at(end) == code) ++end;
            if (code != cNone) {
                SyntaxRange range;
                range.start = i;
                range.length = end - i;
                range.kind = SyntaxKind(code >> 1);
                range.error = code & 1;
                res << range;
            }
            i = end;
        }
        return res;
    }
};

QList<QPair<int, QPair<int,int>>> toList(const QMap<int, QPair<int,int>> &map)
{
    QList<QPair<int, QPair<int,int>>> res;
    res.reserve(map.size());
    for (auto it = map.constBegin(); it != map.constEnd(); ++it)
        res << QPair<int, QPair<int,int>>(it.key(), it.value());
    return res;
}

} // namespace

CodeRelationIndex SyntaxEngine::highlightLine(const QString &text, CodeRelationIndex entryCode, LineSyntax &result,
                                              int maxLineLength)
{
    result = LineSyntax();
    CodeRelationIndex cri = (entryCode < 0 || entryCode >= mCodes.size()) ? 0 : entryCode;

    if (maxLineLength >= 0 && text.length() >= maxLineLength) {
        result.state = LineSyntax::TooLong;
        cri = purgeCode(cri);
        setFlags(cri, result);
        return cri;
    }
    result.state = LineSyntax::Highlighted;

    RangeCollector formats(int(text.length()));
    QMap<int, QPair<int, int>> blockSyntax;
    int index = 0;
    QList<QPoint> postHighlights;
    postHighlights << QPoint(0, int(text.length())-1);

    {
        const CodeRelation &codeRel = mCodes.at(cri);
        blockSyntax.insert(0, QPair<int,int>(int(codeRel.blockCode.kind()), codeRel.blockCode.flavor()));
    }

    bool emptyLineKinds = true;
    TDEB(true, text)

    NestingData nestingData;
    while (index < text.length()) {
        CodeRelation codeRel = mCodes.at(cri);
        int nextStatement = startOfNextStatement(codeRel.blockCode.kind(), text, index);
        if (nextStatement >= 0) {
            // statement without semicolon followed by a new statement: proceed like after a semicolon
            cri = getCode(cri, SyntaxShift::reset, SyntaxBlock(), SyntaxFlags());
            index = nextStatement;
            continue;
        }
        SyntaxAbstract* syntax = mKinds.value(codeRel.blockCode.kind());
        if (!syntax) {
            DEB() << "no Syntax for " << syntaxKindName(codeRel.blockCode.kind());
            result.ranges = formats.ranges();
            result.blockSyntax = toList(blockSyntax);
            setFlags(cri, result);
            return cri;
        }
        SyntaxState state;
        state.flavor = codeRel.blockCode.flavor();
        state.setSyntaxFlags(codeRel.syntaxFlags);
        bool stack = true;
         // detect end of valid trailing characters for current syntax
        SyntaxBlock tailBlock = syntax->validTail(text, index, state, stack);
        if (stack) emptyLineKinds = false;
        if (tailBlock.isValid())
            state = tailBlock.state;

        // HOWTO(JM) For kinds redefined with a DCO:
        //   - add new Syntax to mKinds
        //   - create a new full set of Syntax in mCodes with just the new one replaced
        // -> result: the top code will change from 0 to the new Standard top
        SyntaxBlock nextBlock;
        for (const SyntaxKind &nextKind: syntax->nextKinds(emptyLineKinds)) {
            SyntaxAbstract* testSyntax = mKinds.value(nextKind);
            if (testSyntax) {
                SyntaxBlock testBlock = testSyntax->find(syntax->kind(), state, text, index);
                if (testBlock.isValid()) {
                    if (!nextBlock.isValid() || nextBlock.start > testBlock.start) {
                        nextBlock = testBlock;
                        QStringList doc = testBlock.syntax->docForLastRequest();
                        if (!doc.isEmpty())
                            result.docs << SyntaxDoc{testBlock.start, testBlock.end, doc};
                    }
                }
            }
        }
        if (!nextBlock.isValid()) {
            if (!tailBlock.isValid()) {
                // no valid characters found, mark error
                index = int(text.length());
                cri = getCode(cri, SyntaxShift::reset, tailBlock, tailBlock.state.syntaxFlags());
                continue;
            }
            nextBlock = tailBlock;
        } else {
            emptyLineKinds = false;
            if (tailBlock.isValid()) {
                if (nextBlock.start < tailBlock.end) tailBlock.end = nextBlock.start;
                if (tailBlock.isValid()) {
                    if (tailBlock.syntax->kind() != SyntaxKind::Standard) {
                        formats.set(tailBlock.start, tailBlock.length(), tailBlock.syntax->kind(), false);
                        TDEB(tailBlock.syntax, QString(tailBlock.start, ' ') + QString(tailBlock.length(), '.')
                              + " " + tailBlock.syntax->name() + " flav_" + QString::number(state.flavor)
                              + "  (tail from " + syntax->name() + ")")
                        scanParentheses(text, tailBlock, syntax->kind(), nestingData);
                    }
                    cri = getCode(cri, tailBlock.shift, tailBlock, tailBlock.state.syntaxFlags());
                }
            }
        }

        if (nextBlock.error && nextBlock.length() > 0) {
            formats.set(nextBlock.start, nextBlock.length(), nextBlock.syntax->kind(), true);
        } else if (nextBlock.syntax->kind() != SyntaxKind::Standard) {
            if (mPostKindBlocker.contains(nextBlock.syntax->kind()) && postHighlights.last().y() > nextBlock.start) {
                // CommentLine, CommentBlock, CommentEndline, CommentInline
                postHighlights[postHighlights.size()-1].setY(nextBlock.start);
                if (nextBlock.syntax->kind() == SyntaxKind::CommentInline)
                    postHighlights << QPoint(nextBlock.end, int(text.length())-1);
            }

            formats.set(nextBlock.start, nextBlock.length(), nextBlock.syntax->kind(), false);
            TDEB(nextBlock.syntax, QString(nextBlock.start, ' ') + QString(nextBlock.length(), '_')
                  + " " + nextBlock.syntax->name() + " flav_" + QString::number(nextBlock.state.flavor)
                  + "  (next from " + syntax->name() + ")")
            if (nextBlock.syntax->kind() == SyntaxKind::Semicolon) emptyLineKinds = true;
        }
        scanParentheses(text, nextBlock, syntax->kind(), nestingData);
        index = nextBlock.end;
        cri = getCode(cri, nextBlock.shift, nextBlock, nextBlock.state.syntaxFlags());

        QMap<int, QPair<int, int> >::Iterator it = blockSyntax.insert(nextBlock.end,
                                     QPair<int,int>(int(nextBlock.syntax->kind()), nextBlock.state.flavor));
        if (it.key() > 0) {
            // adjust previous tailBlock
            --it;
            if (it.key() < nextBlock.start) {
                blockSyntax.insert(nextBlock.start, it.value());
                if (it.key() > 0)
                    blockSyntax.remove(it.key());
            }
        }
        result.parts << SyntaxPart{nextBlock.end, nextBlock.syntax->kind(), nextBlock.state.flavor};
    }

    // check post highlights
    for (const QPoint &p : std::as_const(postHighlights)) {
        for (int i = p.x(); i <= p.y(); ++i) {
            if (text.at(i) == '%') {
                for (SyntaxAbstract* testSyntax : std::as_const(mPostSyntax)) {
                    if (testSyntax) {
                        SyntaxBlock nextBlock = testSyntax->find(SyntaxKind::Standard, SyntaxState(), text, i);
                        if (nextBlock.isValid()) {
                            TDEB(nextBlock.syntax, QString(nextBlock.start, ' ') + QString(nextBlock.length(), '_')
                                  + " " + nextBlock.syntax->name())
                            formats.set(nextBlock.start, nextBlock.length(), nextBlock.syntax->kind(), false);
                            QMap<int, QPair<int, int>>::Iterator it = blockSyntax.upperBound(nextBlock.start);
                            while (it != blockSyntax.end() && it.key() < nextBlock.end) {
                                int key = it.key();
                                ++it;
                                blockSyntax.remove(key);
                            }
                            blockSyntax.insert(nextBlock.end, QPair<int,int>(int(nextBlock.syntax->kind()), nextBlock.state.flavor));
                            i = nextBlock.end-1;
                            break;
                        }
                    }
                }
            }
        }
    }

    result.ranges = formats.ranges();
    result.blockSyntax = toList(blockSyntax);
    result.nesting = nestingData;
    cri = purgeCode(cri);
    setFlags(cri, result);

    TDEB(true, text + "      _" + codeDeb(cri) + " [nesting " + QString::number(nestingData.impact()) + "]"
         + (mCodes.at(cri).syntaxFlags.isNull() ? "" : " @" + mCodes.at(cri).syntaxFlags->value(flagSuffixName)))
    return cri;
}

void SyntaxEngine::setFlags(CodeRelationIndex cri, LineSyntax &result) const
{
    if (cri < 0 || cri >= mCodes.size()) return;
    const SyntaxFlags &flags = mCodes.at(cri).syntaxFlags;
    result.hasFlags = !flags.isNull();
    if (result.hasFlags)
        result.flags = *flags;  // implicitly shared copy, the source is never modified (see SyntaxState::clone)
}

const QList<SyntaxKind> SyntaxEngine::cInvalidParenthesesSyntax = {
    SyntaxKind::Dco,
    SyntaxKind::DcoBody,
    SyntaxKind::DcoComment,
    SyntaxKind::Title,
    SyntaxKind::String,
    SyntaxKind::Assignment,
    SyntaxKind::CommentLine,
    SyntaxKind::CommentBlock,
    SyntaxKind::CommentEndline,
    SyntaxKind::CommentInline,
    SyntaxKind::IgnoredBlock,
    SyntaxKind::DeclarationSetType,
    SyntaxKind::DeclarationVariableType,
    SyntaxKind::Declaration,
    SyntaxKind::IdentifierDescription,
    SyntaxKind::Embedded,
    SyntaxKind::EmbeddedEnd,
};

const QString SyntaxEngine::cValidParentheses("{[(}])/");
const QString SyntaxEngine::cSpecialBlocks("\"\'\"\'"); // ("[\"\']\"\'");

void SyntaxEngine::scanParentheses(const QString &text, SyntaxBlock block, SyntaxKind preKind, NestingData &nestingData)
{
    int start = block.start;
    int len = block.length();
    int flavor = block.state.flavor;
    SyntaxKind kind = block.syntax->kind();
    SyntaxKind postKind = block.next;

    bool inBlock = false;
    if (kind == SyntaxKind::Embedded) {
        nestingData.addOpener('E', start);
        return;
    } else if (kind == SyntaxKind::Dco && postKind == SyntaxKind::EmbeddedBody) {
        nestingData.addOpener('M', start);
        return;
    } else if (kind == SyntaxKind::EmbeddedEnd) {
        nestingData.addCloser('e', start);
        return;
    } else if (preKind == SyntaxKind::EmbeddedBody && kind == SyntaxKind::Dco) {
        nestingData.addCloser('m', start);
        return;
    } else if (kind == SyntaxKind::Dco) {
        if (flavor > 0 && flavor <= cFlavorChars.size()) {
            if (flavor%2)
                nestingData.addOpener(cFlavorChars.at(flavor-1), start);
            else
                nestingData.addCloser(cFlavorChars.at(flavor-1), start);
            return;
        }
    }
    if (cInvalidParenthesesSyntax.contains(kind)) return;
    for (int i = start; i < start+len; ++i) {
        if (i >= text.length()) break;
        int iPara = int(cValidParentheses.indexOf(text.at(i)));
        if (iPara == 6) {
            if (kind == SyntaxKind::IdentifierAssignmentEnd) {
                nestingData.addCloser('\\', i);
            } else if (kind == SyntaxKind::IdentifierAssignment) {
                nestingData.addOpener('/', i);
            }
        } else if (iPara >= 0) {
            if (iPara<3)
                nestingData.addOpener(text.at(i), i);
            else
                nestingData.addCloser(text.at(i), i);

        }
        int blockKind = int(cSpecialBlocks.indexOf(text.at(i)));
        if (!inBlock && blockKind >= 0 && blockKind < cSpecialBlocks.length()/2) {
            int iEnd = int(text.indexOf(cSpecialBlocks.at(blockKind + cSpecialBlocks.length()/2), i+1));
            i = (iEnd > 0) ? iEnd-1 : int(text.length())-1;
            inBlock = true;
        } else {
            inBlock = false;
        }
    }
}

int SyntaxEngine::addCode(BlockCode code, const SyntaxFlags &synFlags, CodeRelationIndex parentIndex)
{
    CodeRelation sc(code, synFlags, parentIndex);
    if (code.code() < 0)
        EXCEPT() << "Can't generate code for invalid BlockCode";
    int index = int(mCodes.indexOf(sc));
    if (index >= 0)
        return index;
    mCodes << sc;
    return int(mCodes.length())-1;
}

CodeRelationIndex SyntaxEngine::getCode(CodeRelationIndex cri, SyntaxShift shift, const SyntaxBlock &block,
                                        const SyntaxFlags &synFlags)
{
    cri = qBound(0, cri, int(mCodes.size()));
    if (shift == SyntaxShift::skip) {
        return cri;
    } else if (shift == SyntaxShift::out) {
        return mCodes.at(cri).prevCodeRelIndex;
    } else if (shift == SyntaxShift::in) {
        return addCode(BlockCode(block.next, block.state.flavor), synFlags, cri);
    } else if (shift == SyntaxShift::shift) {
        return addCode(BlockCode(block.syntax->kind(), block.state.flavor), synFlags, mCodes.at(cri).prevCodeRelIndex);
    }

    // SyntaxShift::reset
    while (mCodes.at(cri).blockCode.kind() != SyntaxKind::Standard) {
        cri = mCodes.at(cri).prevCodeRelIndex;
    }
    return cri;
}

int SyntaxEngine::purgeCode(CodeRelationIndex cri)
{
    if (cri < 0) return 0;
    SyntaxKind kind = mCodes.at(cri).blockCode.kind();
    while (mSingleLineKinds.contains(kind) && kind != SyntaxKind::Standard) {
        cri = mCodes.at(cri).prevCodeRelIndex;
        kind = mCodes.at(cri).blockCode.kind();
    }
    return cri;
}

QString SyntaxEngine::codeDeb(CodeRelationIndex cri)
{
    QString res = QString("%1|").arg(cri) + syntaxKindName(mCodes.at(cri).blockCode.kind());
    while (cri > 0 && cri != mCodes.at(cri).prevCodeRelIndex) {
        cri = mCodes.at(cri).prevCodeRelIndex;
        res = syntaxKindName(mCodes.at(cri).blockCode.kind()) + "["
                + QString::number(mCodes.at(cri).blockCode.flavor()) + "], " + res;
    }
    return res;
}

void SyntaxEngine::syntaxDebug(const QString &text)
{
#ifdef SYNTAXDEBUG
    DEB() << text;
#else
    Q_UNUSED(text)
#endif
}

} // namespace syntax
} // namespace studio
} // namespace gams
