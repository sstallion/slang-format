// Copyright 2026 Steven Stallion
// SPDX-License-Identifier: MIT

#include "FormatPrinter.h"
#include "TokenHelper.h"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include <slang/parsing/Token.h>
#include <slang/parsing/TokenKind.h>
#include <slang/syntax/AllSyntax.h>
#include <slang/syntax/SyntaxKind.h>
#include <slang/syntax/SyntaxNode.h>
#include <slang/syntax/SyntaxTree.h>
#include <slang/text/SourceManager.h>
#include <slang/util/BumpAllocator.h>
#include <slang/util/Util.h>

using namespace slang;
using namespace slang::format;
using namespace slang::parsing;
using namespace slang::syntax;

namespace {

bool isBlank(char ch) {
    return ch == ' ' || ch == '\t';
}

/// Returns the size of @p text without its trailing spaces and tabs after @p start, keeping the one
/// that follows a backslash, which lexes differently without it.
size_t trimmedSize(std::string_view text, size_t start = 0) {
    auto size = text.size();
    while (size > start && isBlank(text[size - 1])) {
        size--;
    }
    if (size < text.size() && size > 0 && text[size - 1] == '\\') {
        size++;
    }
    return size;
}

/// Removes the spaces and tabs at the end of @p text.
void trimEnd(std::string& text) {
    text.resize(trimmedSize(text));
}

/// Returns @p text without the spaces and tabs that end each of its lines but the last.
std::string trimLineEnds(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (auto ch : text) {
        if (ch == '\n') {
            trimEnd(result);
        }
        result += ch;
    }
    return result;
}

bool isOpenDelimiter(char ch) {
    return ch == '(' || ch == '[' || ch == '{';
}

bool matchesPragma(std::string_view text, std::string_view pragma) {
    auto trim = [](std::string_view s) {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
            s.remove_prefix(1);
        }

        while (!s.empty() &&
               (s.back() == ' ' || s.back() == '\t' || s.back() == '\n' || s.back() == '\r')) {
            s.remove_suffix(1);
        }
        return s;
    };

    text = trim(text);
    if (text.starts_with("//")) {
        text.remove_prefix(2);
        return trim(text) == pragma;
    }

    if (text.starts_with("/*") && text.ends_with("*/")) {
        text.remove_prefix(2);
        text.remove_suffix(2);
        return trim(text) == pragma;
    }

    return false;
}

bool isBlockOpen(TokenKind kind) {
    return kind == TokenKind::BeginKeyword || kind == TokenKind::ForkKeyword;
}

bool isBlockClose(TokenKind kind) {
    return kind == TokenKind::EndKeyword || kind == TokenKind::JoinKeyword ||
           kind == TokenKind::JoinAnyKeyword || kind == TokenKind::JoinNoneKeyword;
}

} // namespace

namespace slang::format {

void FormatPrinter::captureTokenSpacing(Token tok) {
    auto srcSpaces = static_cast<unsigned>(leadingWhitespaceLength(tok));
    unsigned outSpaces = 0;
    for (auto it = output.rbegin(); it != output.rend() && *it == ' '; ++it) {
        outSpaces++;
    }
    currentLineMeta.tokenSpacings.push_back({.sourceSpaces = srcSpaces, .outputSpaces = outSpaces});
}

void FormatPrinter::breakBeforeClose(Token closeTok) {
    if (!formatEnabled || atLineStart || hasLeadingNewline(closeTok)) {
        return;
    }

    if (closeTok.kind == TokenKind::CloseBrace) {
        spaceBeforeCloseBracePending = false;
    }
    else if (closeTok.kind == TokenKind::CloseParenthesis) {
        spaceBeforeCloseParenPending = false;
    }

    forceNewline();
}

void FormatPrinter::emitDeferredSpaces() {
    if (after.operatorToken && shouldSpaceAroundOperator()) {
        output += ' ';
    }
    if (after.comma && style.SpaceAfterComma) {
        output += ' ';
    }
    if (after.semicolon && style.SpaceAfterSemicolon) {
        output += ' ';
    }
    if (afterPackedDimCloseBracket && style.SpaceAfterBrackets.PackedDimensions) {
        output += ' ';
    }
    if (afterUnpackedDimCloseBracket && style.SpaceAfterBrackets.UnpackedDimensions) {
        output += ' ';
    }
    if (after.openBrace && style.SpacesInBraces) {
        output += ' ';
    }
    if (after.openBracket && inDimension() && style.SpacesInBrackets) {
        output += ' ';
    }
    if (after.openParen && style.SpacesInParens) {
        output += ' ';
    }
}

void FormatPrinter::markLineContent() {
    if (atLineStart) {
        lineDepth = depth;
    }

    atLineStart = false;
}

void FormatPrinter::emitDirectiveTrivia(const Trivia& t) {
    auto* node = t.syntax();
    if (node == nullptr) {
        return;
    }

    if (node->kind == SyntaxKind::MacroUsage) {
        emitMacroUsage(t);
        return;
    }

    auto it = node->tokens_begin();
    auto end = node->tokens_end();
    if (it == end) {
        return;
    }

    auto first = *it;
    for (const auto& inner : first.trivia()) {
        emitTrivia(inner);
    }

    if (atLineStart) {
        currentLineMeta.kind = LineMetadata::Kind::Comment;
    }

    emitRawText(first.rawText());
    markLineContent();
    it++;

    for (; it != end; ++it) {
        auto tok = *it;
        for (const auto& inner : tok.trivia()) {
            emitDirectiveInnerTrivia(inner);
        }

        if (isBlockClose(tok.kind) && depth > 0) {
            depth--;
        }

        if (formatEnabled && atLineStart && depth > 0) {
            emitIndent();
        }
        emitRawText(tok.rawText());
        markLineContent();

        if (isBlockOpen(tok.kind)) {
            depth++;
        }
    }

    markLineContent();
}

void FormatPrinter::emitDirectiveInnerTrivia(const Trivia& t) {
    switch (t.kind) {
        case TriviaKind::EndOfLine:
            // A newline escaped by a line comment continues the line, as a line continuation does,
            // so the next line keeps its indentation.
            if (std::exchange(commentEscapesNewline, false)) {
                emitRawText(t.getRawText());
            }
            else {
                emitTrivia(t);
            }
            break;
        case TriviaKind::Whitespace:
            if (!formatEnabled || !atLineStart || depth == 0) {
                output += t.getRawText();
            }
            break;
        case TriviaKind::BlockComment:
        case TriviaKind::LineComment:
            commentEscapesNewline = t.kind == TriviaKind::LineComment &&
                                    t.getRawText().ends_with('\\');
            if (formatEnabled && atLineStart && depth > 0) {
                emitIndent();
            }
            if (t.kind == TriviaKind::LineComment && formatEnabled) {
                padBeforeMacroBodyComment();
            }
            output += t.getRawText();
            markLineContent();
            break;
        default:
            break;
    }
}

void FormatPrinter::padBeforeMacroBodyComment() {
    const auto size = trimmedSize(output);
    if (size == 0 || output[size - 1] == '\n') {
        return;
    }

    output.resize(size);
    padBeforeTrailingComment(output.size());
}

void FormatPrinter::emitMacroUsage(const Trivia& t) {
    auto it = t.syntax()->tokens_begin();
    auto end = t.syntax()->tokens_end();
    if (it == end) {
        return;
    }

    // The usage is printed as written, including the arguments; the trivia of its first token is
    // the source trivia before the usage.
    auto first = *it;
    std::string text{first.rawText()};
    for (it++; it != end; ++it) {
        for (const auto& inner : (*it).trivia()) {
            if (inner.kind == TriviaKind::EndOfLine) {
                trimEnd(text);
            }
            text += trimLineEnds(inner.getRawText());
        }
        text += (*it).rawText();
    }

    auto stored = alloc.copyFrom(std::span<const char>{text});
    emitToken(Token{alloc, TokenKind::Identifier, first.trivia(),
                    std::string_view{stored.data(), stored.size()}, first.location()});
}

bool FormatPrinter::isExpanded(Token tok) const {
    return sourceManager != nullptr && sourceManager->isMacroLoc(tok.location());
}

void FormatPrinter::emitExpandedToken(Token tok) {
    // The other trivia of an expanded token comes from the macro body.
    for (const auto& t : tok.trivia()) {
        if (t.kind == TriviaKind::Directive && t.syntax() != nullptr &&
            t.syntax()->kind == SyntaxKind::MacroUsage) {
            emitMacroUsage(t);
        }
    }

    // State set for this token (e.g. the operator flag) must not apply to the next printed token.
    triviaSkip = 0;
    beforeOperator = false;
    inExpansion = true;
}

void FormatPrinter::emitEndTokenTrivia(Token tok) {
    if (!tok || tok.isMissing()) {
        return;
    }

    auto trivia = tok.trivia();
    bool foundEol{false};
    for (const auto& t : trivia) {
        if (t.kind == TriviaKind::EndOfLine) {
            foundEol = true;
            break;
        }
    }

    if (!foundEol) {
        return;
    }

    for (const auto& t : trivia) {
        emitTrivia(t);
    }
    triviaSkip = trivia.size();
}

size_t FormatPrinter::indentWidth() const {
    if (parenAlignColumn > 0) {
        return parenAlignColumn;
    }
    if (portItemNextIndent) {
        return ((depth - 1) * style.IndentWidth) + style.ParameterPortListIndentWidth;
    }
    if (bracketIndent) {
        return *bracketIndent + (nextIsPrimary ? 0 : style.ContinuationIndentWidth);
    }
    size_t w = static_cast<size_t>(depth) * style.IndentWidth;
    if (!nextIsPrimary) {
        w += style.ContinuationIndentWidth;
    }
    return w;
}

size_t FormatPrinter::currentLineIndent() const {
    const auto line = std::string_view{output}.substr(lineStart);
    const auto pos = line.find_first_not_of(' ');
    return pos == std::string_view::npos ? line.size() : pos;
}

void FormatPrinter::emitIndent() {
    output.append(indentWidth(), ' ');
    if (parenAlignColumn == 0 && portItemNextIndent) {
        portItemNextIndent = false;
    }
}

size_t FormatPrinter::emitLeadingTrailingComment(Token tok) {
    size_t consumed = 0;
    for (const auto& t : tok.trivia()) {
        emitTrivia(t);
        consumed++;
        if (t.kind == TriviaKind::EndOfLine) {
            break;
        }
    }
    return consumed;
}

void FormatPrinter::emitRawText(std::string_view raw) {
    resolvePendingBlockComment(false);
    output += raw;
    for (auto ch : raw) {
        if (ch == '\n') {
            outputLineNumber++;
        }
    }
}

void FormatPrinter::emitSeparator(Token tok) {
    // A suppression applies to the next token only, even when it is already separated.
    const bool suppress = std::exchange(suppressSeparator, false);
    if (!formatEnabled || atLineStart || after.integerBase) {
        return;
    }

    auto raw = tok.rawText();
    if (raw.empty() || output.empty()) {
        return;
    }

    if (output.back() == ' ') {
        return;
    }

    if (suppress) {
        if (needsSeparator(output.back(), raw.front())) {
            output += ' ';
        }
        return;
    }

    if (needsSeparator(output.back(), raw.front()) || needsSpaceBetween(lastTokenKind, tok.kind)) {
        output += ' ';
    }
}

void FormatPrinter::emitToken(Token tok) {
    if (!tok || tok.isMissing() || tok.kind == TokenKind::Placeholder) {
        return;
    }

    if (isExpanded(tok)) {
        emitExpandedToken(tok);
        return;
    }

    inExpansion = false;

    // Leading trivia (e.g. a line break before an operator) must not drop the operator flag, which
    // controls the space after the operator.
    const auto isOperator = beforeOperator;
    auto trivia = tok.trivia();
    for (size_t i = triviaSkip; i < trivia.size(); i++) {
        emitTrivia(trivia[i]);
    }
    triviaSkip = 0;
    beforeOperator = isOperator && formatEnabled;

    resolvePendingBlockComment(tok.kind == TokenKind::EndOfFile);

    if (!atLineStart) {
        emitDeferredSpaces();
    }

    auto raw = tok.rawText();
    emitSeparator(tok);

    const bool wasLineStart = atLineStart;
    if (atLineStart) {
        if (nextLineKind) {
            currentLineMeta.kind = *nextLineKind;
            nextLineKind.reset();
        }

        if (formatEnabled && !raw.empty()) {
            emitIndent();
        }

        atLineStart = false;
    }

    if (formatEnabled && !wasLineStart && needsStripBefore(tok.kind)) {
        stripTrailingSpaces();
    }

    if (formatEnabled && tok.kind == TokenKind::CloseBracket && bracketDepth > 0) {
        bracketDepth--;
    }

    if (formatEnabled && !atLineStart) {
        normalizeBeforeClose(tok.kind);
    }

    if (formatEnabled && !wasLineStart && beforeOperator) {
        stripTrailingSpaces();
        if (shouldSpaceAroundOperator()) {
            output += ' ';
        }
    }
    normalizeBeforeOpen(tok.kind);

    if (!wasLineStart && formatEnabled && !skipSpacingCapture) {
        captureTokenSpacing(tok);
    }
    skipSpacingCapture = false;

    keepTokensApart(raw, wasLineStart);
    output += raw;
    if (wasLineStart) {
        lineDepth = depth;
    }

    nextIsPrimary = false;
    emptyLineCount = 0;
    lastTokenIsBasedValue = after.integerBase;
    updateAfterTokenFlags(tok);
    lastTokenKind = tok.kind;
    lastTokenText = raw;
}

void FormatPrinter::keepTokensApart(std::string_view raw, bool wasLineStart) {
    // Removing spaces (e.g. around operators) must not join tokens into different ones.
    if (formatEnabled && !wasLineStart && output.ends_with(lastTokenText) &&
        needsSpaceToKeepTokens(lastTokenText, lastTokenIsBasedValue, raw)) {
        output += ' ';
    }
}

void FormatPrinter::emitWhitespace(const Trivia& t) {
    if (!formatEnabled) {
        output += t.getRawText();
    }
    else if (!atLineStart && output.ends_with('\\')) {
        blankAfterBackslash = t.getRawText().front();
    }
}

void FormatPrinter::keepBlankAfterBackslash() {
    // A backslash followed by whitespace lexes differently from one followed by a newline.
    if (blankAfterBackslash != '\0' && output.ends_with('\\')) {
        output += blankAfterBackslash;
    }
    blankAfterBackslash = '\0';
}

void FormatPrinter::emitTrivia(const Trivia& t) {
    if (t.kind == TriviaKind::EndOfLine) {
        beforeOperator = false;
        after = {};
        spaceBeforeCloseBracePending = false;
        spaceBeforeCloseBracketPending = false;
        spaceBeforeCloseParenPending = false;
        suppressSeparator = false;

        if (atLineStart) {
            if (shouldSuppressBlankLine()) {
                return;
            }

            // A blank line in a format-off region keeps its whitespace until here.
            stripTrailingSpaces();
            currentLineMeta.kind = LineMetadata::Kind::Empty;
            output += '\n';
            finalizeLine();
            lineStart = output.size();
        }
        else {
            emptyLineCount = 0;
            resolvePendingBlockComment(true);
            stripTrailingSpaces();
            keepBlankAfterBackslash();
            output += '\n';
            finalizeLine();
            lineStart = output.size();
            atLineStart = true;
        }
        return;
    }

    if (t.kind == TriviaKind::Whitespace) {
        emitWhitespace(t);
        return;
    }

    emitDeferredSpaces();
    beforeOperator = false;
    after = {};

    auto raw = t.getRawText();

    if (t.kind == TriviaKind::LineComment || t.kind == TriviaKind::BlockComment) {
        const bool isOff = formatEnabled && (matchesPragma(raw, "slang-format off") ||
                                             matchesPragma(raw, "verilog_format: off"));
        const bool isOn = !formatEnabled && (matchesPragma(raw, "slang-format on") ||
                                             matchesPragma(raw, "verilog_format: on"));

        if (atLineStart) {
            currentLineMeta.kind = LineMetadata::Kind::Comment;
            lineStartBlockComment = t.kind == TriviaKind::BlockComment;
        }
        else {
            spaceBeforeComment(t.kind);
        }

        // Indent while still in the current format state (before toggling).
        if (formatEnabled && atLineStart) {
            output.append(indentWidth(), ' ');
        }
        output += trimLineEnds(raw);
        markLineContent();

        formatEnabled = isOn || (formatEnabled && !isOff);
        return;
    }

    switch (t.kind) {
        case TriviaKind::Directive:
            emitDirectiveTrivia(t);
            break;
        case TriviaKind::SkippedSyntax:
        case TriviaKind::SkippedTokens:
            emitSkippedTrivia(t);
            break;
        default:
            output += raw;
            break;
    }
}

void FormatPrinter::emitSkippedTrivia(const Trivia& t) {
    // Skipped source is emitted like a format-off region so that none of it is lost. When the
    // printer has already started a new line, the source line break and indentation before the
    // skipped source are replaced by the printer's indentation so that repeated runs are stable.
    const auto saved = formatEnabled;
    auto reindent = formatEnabled && atLineStart;
    if (formatEnabled) {
        // Spaces the printer added for the preceding token are replaced by the source whitespace.
        stripTrailingSpaces();
    }

    formatEnabled = false;
    if (t.kind == TriviaKind::SkippedTokens) {
        for (const auto tok : t.getSkippedTokens()) {
            emitVerbatim(tok, reindent);
        }
    }
    else if (const auto* node = t.syntax(); node != nullptr) {
        emitVerbatim(*node, reindent);
    }
    formatEnabled = saved;
}

void FormatPrinter::emitVerbatim(const SyntaxNode& node, bool& reindent) {
    for (size_t i = 0; i < node.getChildCount(); i++) {
        if (const auto* child = node.childNode(i); child != nullptr) {
            emitVerbatim(*child, reindent);
        }
        else if (const auto tok = node.childToken(i)) {
            emitVerbatim(tok, reindent);
        }
    }
}

void FormatPrinter::emitVerbatim(Token tok, bool& reindent) {
    const auto indent = [&] {
        if (reindent) {
            emitIndent();
            reindent = false;
        }
    };

    for (const auto& trivia : tok.trivia()) {
        if (reindent &&
            (trivia.kind == TriviaKind::Whitespace || trivia.kind == TriviaKind::EndOfLine)) {
            continue;
        }

        indent();
        emitTrivia(trivia);
    }

    indent();
    output += tok.rawText();
    atLineStart = false;
}

void FormatPrinter::ensureSingleSpace() {
    if (!formatEnabled || atLineStart) {
        return;
    }

    stripTrailingSpaces();
    output += ' ';
}

void FormatPrinter::ensureSpace() {
    if (formatEnabled && !atLineStart && !output.empty() && output.back() != ' ') {
        output += ' ';
    }
}

void FormatPrinter::finalizeLine() {
    currentLineMeta.depth = lineDepth;
    currentLineMeta.lineNumber = outputLineNumber++;
    lineMetadata.push_back(std::move(currentLineMeta));
    currentLineMeta = {};
}

void FormatPrinter::forceNewline() {
    // The layout of an expansion is not printed, so no line break is inserted inside it.
    if (inExpansion) {
        return;
    }

    resolvePendingBlockComment(true);
    stripTrailingSpaces();
    output += '\n';
    finalizeLine();
    lineStart = output.size();
    atLineStart = true;
}

void FormatPrinter::breakBeforeOneStatementPerLine(Token tok) {
    if (style.OneStatementPerLine) {
        breakBefore(tok);
    }
}

void FormatPrinter::breakBefore(Token tok) {
    if (!formatEnabled || atLineStart || !tok || tok.isMissing() || hasLeadingNewline(tok)) {
        return;
    }

    // Comments before the token stay on the current line as trailing comments.
    if (hasLeadingComment(tok)) {
        for (const auto& t : tok.trivia()) {
            emitTrivia(t);
        }
        triviaSkip = tok.trivia().size();
    }

    forceNewline();
}

bool FormatPrinter::inDimension() const {
    return inPackedDimension || inUnpackedDimension;
}

void FormatPrinter::insertBlankLineBefore(Token firstToken) {
    if (hasLeadingBlankLine(firstToken) || outputHasBlankLine()) {
        return;
    }

    if (hasLeadingTrailingComment(firstToken)) {
        triviaSkip = emitLeadingTrailingComment(firstToken);
    }

    if (!atLineStart) {
        forceNewline();
    }

    output += '\n';
    currentLineMeta.kind = LineMetadata::Kind::Empty;
    finalizeLine();
    lineStart = output.size();
    emptyLineCount = style.MaxEmptyLinesToKeep;
}

bool FormatPrinter::needsStripBefore(TokenKind kind) {
    return kind == TokenKind::Comma || kind == TokenKind::Semicolon;
}

void FormatPrinter::normalizeBeforeClose(TokenKind kind) {
    if (spaceBeforeCloseBracePending && kind == TokenKind::CloseBrace) {
        stripTrailingSpaces();
        if (style.SpacesInBraces) {
            output += ' ';
        }
    }
    if (spaceBeforeCloseBracketPending && kind == TokenKind::CloseBracket) {
        stripTrailingSpaces();
        if (inDimension() && style.SpacesInBrackets) {
            output += ' ';
        }
    }
    if (spaceBeforeCloseParenPending && kind == TokenKind::CloseParenthesis) {
        stripTrailingSpaces();
        if (style.SpacesInParens) {
            output += ' ';
        }
    }
}

void FormatPrinter::normalizeBeforeOpen(TokenKind kind) {
    if (!formatEnabled || atLineStart) {
        return;
    }

    if (kind == TokenKind::OpenBracket && !output.empty() && output.back() != ' ') {
        // The spacing after an opening delimiter is controlled by the options of that delimiter.
        if ((inPackedDimension && style.SpaceBeforeBrackets.PackedDimensions &&
             !isOpenDelimiter(output.back())) ||
            (inUnpackedDimension && style.SpaceBeforeBrackets.UnpackedDimensions)) {
            output += ' ';
        }
    }
}

void FormatPrinter::normalizeSpaceBefore(Token next, bool wantSpace, bool suppressNextSeparator) {
    if (!formatEnabled || atLineStart || output.empty() || hasLeadingNewline(next)) {
        return;
    }

    if (wantSpace) {
        ensureSpace();
    }
    else {
        stripTrailingSpaces();
    }

    if (suppressNextSeparator) {
        suppressSeparator = true;
    }
}

bool FormatPrinter::outputHasBlankLine() const {
    return atLineStart && output.size() >= 2 && output[output.size() - 1] == '\n' &&
           output[output.size() - 2] == '\n';
}

void FormatPrinter::padBeforeTrailingComment(size_t pos) {
    size_t existingSpaces = 0;
    while (existingSpaces < pos && output[pos - existingSpaces - 1] == ' ') {
        existingSpaces++;
    }
    if (existingSpaces < style.SpacesBeforeTrailingComments) {
        output.insert(pos, style.SpacesBeforeTrailingComments - existingSpaces, ' ');
    }
}

void FormatPrinter::resolvePendingBlockComment(bool lineEnds) {
    // A block comment that starts the line is separated from code that follows it by a single
    // space.
    if (std::exchange(lineStartBlockComment, false) && !lineEnds && formatEnabled &&
        output.back() != ' ') {
        output += ' ';
    }

    const auto pos = std::exchange(pendingBlockComment, std::string::npos);
    if (pos == std::string::npos) {
        return;
    }

    if (lineEnds) {
        padBeforeTrailingComment(pos);
    }
    else if (formatEnabled && !atLineStart && output.back() != ' ') {
        output += ' ';
    }
}

void FormatPrinter::spaceBeforeComment(TriviaKind kind) {
    if (!formatEnabled) {
        return;
    }

    if (kind == TriviaKind::LineComment) {
        pendingBlockComment = std::string::npos;
        padBeforeTrailingComment(output.size());
        return;
    }

    // A block comment is trailing only if the line ends after it; until then, it is separated by a
    // single space.
    if (!output.empty() && output.back() != ' ' && !isOpenDelimiter(output.back())) {
        output += ' ';
    }
    pendingBlockComment = output.size();
}

FormatPrinter::Result FormatPrinter::print(const SyntaxTree& tree) {
    sourceManager = &tree.sourceManager();
    tree.root().visit(*this);

    // The EndOfFile token is not part of the visited subtree when tree.root()
    // returns a member node (e.g. ModuleDeclarationSyntax). Emit its
    // leading trivia, which carries the final newlines from the source.
    if (tree.root().kind != SyntaxKind::CompilationUnit) {
        // As after the members of a compilation unit, comments before the end of the file start at
        // the top level.
        nextIsPrimary = true;
        emitToken(tree.getMetadata().eofToken);
    }

    // The last line has no line break to strip its trailing whitespace.
    stripTrailingSpaces();
    keepBlankAfterBackslash();
    return {.output = std::move(output), .lineMetadata = std::move(lineMetadata)};
}

bool FormatPrinter::shouldSpaceAroundOperator() const {
    if (!style.SpaceAroundOperators) {
        return false;
    }
    if (bracketDepth > 0 && !style.SpacesInBrackets) {
        return false;
    }
    return true;
}

bool FormatPrinter::shouldSuppressBlankLine() {
    if (style.RemoveEmptyLines || emptyLineCount > 0) {
        emptyLineCount++;
    }
    return formatEnabled && emptyLineCount > style.MaxEmptyLinesToKeep;
}

void FormatPrinter::stripTrailingSpaces() {
    output.resize(trimmedSize(output, lineStart));
}

void FormatPrinter::updateAfterTokenFlags(Token tok) {
    after = {
        .comma = formatEnabled && tok.kind == TokenKind::Comma,
        .integerBase = formatEnabled && tok.kind == TokenKind::IntegerBase,
        .openBrace = formatEnabled && (tok.kind == TokenKind::OpenBrace ||
                                       tok.kind == TokenKind::ApostropheOpenBrace),
        .openBracket = formatEnabled && tok.kind == TokenKind::OpenBracket,
        .openParen = formatEnabled && tok.kind == TokenKind::OpenParenthesis,
        .operatorToken = formatEnabled && beforeOperator,
        .semicolon = formatEnabled && tok.kind == TokenKind::Semicolon,
    };
    beforeOperator = false;

    if (after.openBrace) {
        spaceBeforeCloseBracePending = true;
    }
    if (after.openBracket) {
        spaceBeforeCloseBracketPending = true;
        bracketDepth++;
    }
    if (after.openParen) {
        spaceBeforeCloseParenPending = true;
    }
    const bool afterCloseBracket = formatEnabled && tok.kind == TokenKind::CloseBracket;
    afterPackedDimCloseBracket = afterCloseBracket && inPackedDimension;
    afterUnpackedDimCloseBracket = afterCloseBracket && inUnpackedDimension;
}

void FormatPrinter::visitBody(const StatementSyntax& body) {
    if (BlockStatementSyntax::isKind(body.kind)) {
        nextIsPrimary = true;
        body.visit(*this);
    }
    else {
        depth++;
        nextIsPrimary = true;
        body.visit(*this);
        depth--;
    }
}

void FormatPrinter::visitToken(Token tok) {
    emitToken(tok);
}

} // namespace slang::format
