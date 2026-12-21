// Copyright 2026 Steven Stallion
// SPDX-License-Identifier: MIT

#include "Align.h"
#include "FormatPrinter.h"
#include "Rewriter.h"
#include "slang/format/Format.h"
#include "slang/format/Style.h"

#include <cstddef>
#include <istream>
#include <iterator>
#include <regex>
#include <string>
#include <string_view>

#include <slang/parsing/ParserMetadata.h>
#include <slang/parsing/Token.h>
#include <slang/parsing/TokenKind.h>
#include <slang/syntax/SyntaxNode.h>
#include <slang/syntax/SyntaxTree.h>
#include <slang/text/SourceManager.h>

using namespace slang;
using namespace slang::format;
using namespace slang::parsing;
using namespace slang::syntax;

namespace {

/// Describes how the last line of a file ends, as far as its final newline is concerned.
enum class FileEnd {
    Plain,       ///< A final newline can be added or removed.
    Continued,   ///< A line continuation, whose newline must stay.
    Unterminated ///< A bare backslash, which a newline would make a line continuation.
};

/// Returns how the last line ends if @p tok is the last token of the file.
FileEnd fileEndAfter(Token tok) {
    if (tok.kind == TokenKind::LineContinuation) {
        return FileEnd::Continued;
    }

    return tok.kind == TokenKind::Unknown && tok.rawText() == "\\" ? FileEnd::Unterminated
                                                                   : FileEnd::Plain;
}

/// Returns how the last line of the file ends, from the trivia of its end-of-file token @p eof.
FileEnd classifyFileEnd(Token eof) {
    auto end = FileEnd::Plain;
    for (const auto& t : eof.trivia()) {
        switch (t.kind) {
            case TriviaKind::EndOfLine:
                break;
            case TriviaKind::Whitespace:
                // The whitespace kept after a bare backslash ends its escape.
                end = end == FileEnd::Unterminated ? FileEnd::Plain : end;
                break;
            case TriviaKind::Directive:
                end = fileEndAfter(t.syntax()->getLastToken());
                break;
            case TriviaKind::SkippedTokens:
                end = t.getSkippedTokens().empty() ? FileEnd::Plain
                                                   : fileEndAfter(t.getSkippedTokens().back());
                break;
            default:
                end = FileEnd::Plain;
                break;
        }
    }
    return end;
}

std::string applyOneLineFormatOff(const std::string& output, const std::regex& re) {
    std::string result;
    result.reserve(output.size());
    size_t pos{0};
    while (pos < output.size()) {
        size_t const lineEnd = output.find('\n', pos);
        size_t const nextPos = (lineEnd == std::string::npos) ? output.size() : lineEnd + 1;
        const std::string_view line = std::string_view(output).substr(pos, nextPos - pos);

        // Strip leading whitespace to get the content for regex matching.
        auto trimmed = line;
        while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t')) {
            trimmed.remove_prefix(1);
        }

        if (!trimmed.empty() && std::regex_search(std::string(trimmed), re)) {
            result.append(trimmed);
        }
        else {
            result.append(line);
        }

        pos = nextPos;
    }
    return result;
}

LineEndingStyle resolveLineEnding(std::string_view text, LineEndingStyle lineEnding) {
    if (lineEnding == LineEndingStyle::LF || lineEnding == LineEndingStyle::CRLF) {
        return lineEnding;
    }

    size_t crlfCount = 0;
    size_t lfCount = 0;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '\n') {
            if (i > 0 && text[i - 1] == '\r') {
                crlfCount++;
            }
            else {
                lfCount++;
            }
        }
    }

    if (lineEnding == LineEndingStyle::DeriveCRLF) {
        return lfCount > crlfCount ? LineEndingStyle::LF : LineEndingStyle::CRLF;
    }
    return crlfCount > lfCount ? LineEndingStyle::CRLF : LineEndingStyle::LF;
}

std::string stripCarriageReturns(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (auto c : text) {
        if (c != '\r') {
            result += c;
        }
    }
    return result;
}

std::string applyLineEnding(const std::string& text) {
    std::string result;
    result.reserve(text.size() * 2);
    for (auto c : text) {
        if (c == '\n') {
            result += '\r';
        }
        result += c;
    }
    return result;
}

} // namespace

namespace slang::format {

std::string reformat(std::string_view text, const Style& style) {
    auto resolved = resolveLineEnding(text, style.LineEnding);

    std::string cleaned;
    auto parseInput = text;
    if (text.find('\r') != std::string_view::npos) {
        cleaned = stripCarriageReturns(text);
        parseInput = cleaned;
    }

    SourceManager sm;
    auto tree = SyntaxTree::fromText(parseInput, sm, "source");
    tree = applyBeginEndInsertion(tree, style);
    tree = applyInsertParens(tree, style);
    tree = applyEventSeparator(tree, style);
    tree = applyPackedDimensionBounds(tree, style);
    tree = applyUnpackedDimensionBounds(tree, style);
    FormatPrinter printer(style);

    auto [result, lineMetadata] = printer.print(*tree);
    result = applyAlignment(result, style, lineMetadata);

    if (!style.OneLineFormatOffRegex.empty()) {
        std::regex const re(style.OneLineFormatOffRegex);
        result = applyOneLineFormatOff(result, re);
    }

    // Trailing newlines are replaced by at most one, unless adding or removing it would change how
    // a final backslash lexes.
    result.erase(0, result.find_first_not_of('\n'));
    const auto last = result.find_last_not_of('\n');
    result.resize(last == std::string::npos ? 0 : last + 1);
    if (!result.empty()) {
        const auto end = classifyFileEnd(tree->getMetadata().eofToken);
        if (end == FileEnd::Continued || (end == FileEnd::Plain && style.NewlineAtEndOfFile)) {
            result += '\n';
        }
    }

    if (resolved == LineEndingStyle::CRLF) {
        result = applyLineEnding(result);
    }

    return result;
}

std::string reformat(std::istream& stream, const Style& style) {
    const std::string text{std::istreambuf_iterator<char>(stream), {}};
    return reformat(text, style);
}

} // namespace slang::format
