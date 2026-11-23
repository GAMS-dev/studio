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
#ifndef SYNTAXENGINE_H
#define SYNTAXENGINE_H

#include "syntaxformats.h"
#include "blockcode.h"
#include "blockdata.h"
#include <QSharedPointer>
#include <QSet>

namespace gams {
namespace studio {

typedef int CodeRelationIndex;

namespace syntax {

/// A non-overlapping range of characters of one syntax kind (used to apply the text formats)
struct SyntaxRange
{
    int start = 0;
    int length = 0;
    SyntaxKind kind = SyntaxKind::Standard;
    bool error = false;
    bool operator==(const SyntaxRange &other) const {
        return start == other.start && length == other.length && kind == other.kind && error == other.error;
    }
};

/// A syntax block as found by the parser. A position belongs to the first part whose end is >= the position.
struct SyntaxPart
{
    int end = 0;
    SyntaxKind kind = SyntaxKind::Standard;
    int flavor = 0;
};

/// The documentation of a syntax element (e.g. a DCO or a declaration keyword) in the range [start, end]
struct SyntaxDoc
{
    int start = 0;
    int end = 0;
    QStringList doc;
};

/// The syntax of one line, computed by the SyntaxEngine. It doesn't depend on any GUI object.
struct LineSyntax
{
    enum State {
        Unformatted,    ///> the line is out of the highlighting limits (max lines)
        TooLong,        ///> the line exceeds the max line length: no formats, but the state is passed on
        Highlighted,    ///> the line is fully highlighted
    };

    State state = Unformatted;
    int revision = -1;                  ///> revision of the text this syntax has been computed for
    QList<SyntaxRange> ranges;          ///> ordered, non-overlapping syntax ranges (Standard is left out)
    QList<SyntaxPart> parts;            ///> all syntax blocks in order of appearance
    QList<QPair<int, QPair<int,int>>> blockSyntax; ///> end position -> (kind, flavor), the first entry is the entry state
    QList<SyntaxDoc> docs;              ///> documentation of syntax elements
    NestingData nesting;                ///> parentheses and nesting of this line
    SyntaxFlagData flags;               ///> syntax flags at the end of the line
    bool hasFlags = false;

    /// The syntax kind (as int) at the position in this line, 0 if unknown
    int kindAt(int pos, int *flavor = nullptr) const;
    /// The syntax kinds ordered by end position (for compatibility to the former scanSyntax)
    QMap<int, QPair<int,int>> blockSyntaxMap() const;
    /// The documentation for the syntax at the position
    QStringList docAt(int pos) const;
};

typedef QSharedPointer<const LineSyntax> LineSyntaxPtr;

/// \brief The SyntaxEngine parses GAMS code line by line.
///
/// It is free of any GUI object (QTextDocument, QTextBlock, ...) and therefore can be used in any thread, but each
/// instance must only be used by one thread at a time. The state passed from one line to the next is a
/// CodeRelationIndex that is only valid for the engine instance that created it.
class SyntaxEngine
{
public:
    SyntaxEngine();
    ~SyntaxEngine();
    SyntaxEngine(const SyntaxEngine &) = delete;
    SyntaxEngine &operator=(const SyntaxEngine &) = delete;

    /// \brief Parses one line.
    /// \param text the text of the line
    /// \param entryCode the code returned for the previous line (0 for the first line)
    /// \param result the computed syntax of the line
    /// \param maxLineLength lines with this length or more aren't highlighted (-1 for no limit)
    /// \return the code at the end of this line, to be passed as entryCode to the next line
    CodeRelationIndex highlightLine(const QString &text, CodeRelationIndex entryCode, LineSyntax &result,
                                    int maxLineLength = -1);

    /// The kinds this engine can produce
    QList<SyntaxKind> kinds() const { return mKinds.keys(); }

private:
    struct CodeRelation {
        CodeRelation(BlockCode code, const SyntaxFlags &sFlags, CodeRelationIndex prevCri)
            : blockCode(code), syntaxFlags(sFlags), prevCodeRelIndex(prevCri) {}
        bool operator ==(const CodeRelation &other) const {
            return blockCode == other.blockCode && prevCodeRelIndex == other.prevCodeRelIndex
                    && (syntaxFlags == other.syntaxFlags || equalFlags(other.syntaxFlags)); }
        bool equalFlags(const SyntaxFlags &other) const {
            if (syntaxFlags.isNull() || other.isNull() || syntaxFlags->size() != other->size()) return false;
            SyntaxFlagData::const_iterator iter;
            for (iter = syntaxFlags->constBegin(); iter != syntaxFlags->constEnd() ; ++iter) {
                if (!other->contains(iter.key()) || iter.value() != other->value(iter.key()))
                    return false;
            }
            return true;
        }
        BlockCode blockCode;
        SyntaxFlags syntaxFlags;
        CodeRelationIndex prevCodeRelIndex;
    };
    typedef QHash<SyntaxKind, SyntaxAbstract*> Kinds;
    typedef QList<CodeRelation> CodeRelations;

    void initKind(SyntaxAbstract* syntax);
    int addCode(BlockCode code, const SyntaxFlags &synFlags, CodeRelationIndex parentIndex);
    CodeRelationIndex getCode(CodeRelationIndex cri, SyntaxShift shift, const SyntaxBlock &block, const SyntaxFlags &synFlags);
    int purgeCode(CodeRelationIndex cri);
    void setFlags(CodeRelationIndex cri, LineSyntax &result) const;
    void scanParentheses(const QString &text, SyntaxBlock block, SyntaxKind preKind, NestingData &nestingData);
    QString codeDeb(CodeRelationIndex cri);
    void syntaxDebug(const QString &text);
    void initStatementKeywords();
    int startOfNextStatement(SyntaxKind kind, const QString &text, int index) const;

private:
    QList<SyntaxKind> mSingleLineKinds;
    QSet<SyntaxKind> mImplicitEndKinds;     ///> kinds whose statement ends implicitly when a statement keyword follows
    QSet<QString> mStatementKeywords;       ///> lowercase keywords that start a statement
    QList<SyntaxKind> mPostKindBlocker;
    QList<SyntaxAbstract*> mPostSyntax;
    Kinds mKinds;
    CodeRelations mCodes;
    SharedSyntaxData *mSharedData = nullptr;

    static const QList<SyntaxKind> cInvalidParenthesesSyntax;
    static const QString cValidParentheses;
    static const QString cSpecialBlocks;
};

} // namespace syntax
} // namespace studio
} // namespace gams

Q_DECLARE_METATYPE(gams::studio::syntax::LineSyntaxPtr)

#endif // SYNTAXENGINE_H
