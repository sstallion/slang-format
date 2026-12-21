// Copyright 2026 Steven Stallion
// SPDX-License-Identifier: MIT

#include "slang/format/Format.h"
#include "slang/format/Style.h"
#include "slang/format/styles/Default.h"
#include "slang/util/Dedent.h"

#include <gtest/gtest.h>

using namespace slang::format;
using slang::dedent;

TEST(EmptyLinesAtEndOfFile, FormatOff) {
    const auto style = getDefaultStyle();

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(
        // slang-format off
        module foo;
        endmodule


    )"), style), dedent(R"(
        // slang-format off
        module foo;
        endmodule
    )"));
    // clang-format on
}

TEST(EmptyLinesAtEndOfFile, Removes) {
    const auto style = getDefaultStyle();

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(
        module foo;
        endmodule


    )"), style), dedent(R"(
        module foo;
        endmodule
    )"));
    // clang-format on
}

TEST(EmptyLinesAtStartOfFile, EmptyLinesOnly) {
    const auto style = getDefaultStyle();

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(


    )"), style), "");
    // clang-format on
}

TEST(EmptyLinesAtStartOfFile, Removes) {
    const auto style = getDefaultStyle();

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(


        module foo;
        endmodule
    )"), style), dedent(R"(
        module foo;
        endmodule
    )"));
    // clang-format on
}

TEST(LineEnding, CRLF) {
    auto style = getDefaultStyle();
    style.LineEnding = LineEndingStyle::CRLF;

    EXPECT_EQ(reformat("module foo;\nassign x = 1;\nendmodule\n", style),
              "module foo;\r\n  assign x = 1;\r\nendmodule\r\n");
}

TEST(LineEnding, DeriveCRLF) {
    auto style = getDefaultStyle();
    style.LineEnding = LineEndingStyle::DeriveCRLF;

    EXPECT_EQ(reformat("module foo;\r\nassign x = 1;\r\nendmodule\r\n", style),
              "module foo;\r\n  assign x = 1;\r\nendmodule\r\n");
}

TEST(LineEnding, DeriveCRLFPrefersLF) {
    auto style = getDefaultStyle();
    style.LineEnding = LineEndingStyle::DeriveCRLF;

    EXPECT_EQ(reformat("module foo;\r\nassign x = 1;\nendmodule\n", style),
              "module foo;\n  assign x = 1;\nendmodule\n");
}

TEST(LineEnding, DeriveLF) {
    auto style = getDefaultStyle();
    style.LineEnding = LineEndingStyle::DeriveLF;

    EXPECT_EQ(reformat("module foo;\nassign x = 1;\nendmodule\n", style),
              "module foo;\n  assign x = 1;\nendmodule\n");
}

TEST(LineEnding, DeriveLFPrefersCRLF) {
    auto style = getDefaultStyle();
    style.LineEnding = LineEndingStyle::DeriveLF;

    EXPECT_EQ(reformat("module foo;\nassign x = 1;\r\nendmodule\r\n", style),
              "module foo;\r\n  assign x = 1;\r\nendmodule\r\n");
}

TEST(LineEnding, LF) {
    auto style = getDefaultStyle();
    style.LineEnding = LineEndingStyle::LF;

    EXPECT_EQ(reformat("module foo;\r\nassign x = 1;\r\nendmodule\r\n", style),
              "module foo;\n  assign x = 1;\nendmodule\n");
}

TEST(NewlineAtEndOfFile, EmptyFile) {
    const auto style = getDefaultStyle();

    EXPECT_EQ(reformat("", style), "");
}

TEST(NewlineAtEndOfFile, FormatOff) {
    const auto style = getDefaultStyle();

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(
        // slang-format off
        module foo;
        endmodule)"), style), dedent(R"(
        // slang-format off
        module foo;
        endmodule
    )"));
    // clang-format on
}

TEST(NewlineAtEndOfFile, Inserts) {
    const auto style = getDefaultStyle();

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(
        module foo;
        endmodule)"), style), dedent(R"(
        module foo;
        endmodule
    )"));
    // clang-format on
}

TEST(NewlineAtEndOfFile, KeepsAfterLineContinuation) {
    auto style = getDefaultStyle();
    style.NewlineAtEndOfFile = false;

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(
        `define FOO 1 \

    )"), style), dedent(R"(
        `define FOO 1 \
    )"));
    // clang-format on
}

TEST(NewlineAtEndOfFile, LineCommentInMacro) {
    const auto style = getDefaultStyle();

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(
        `define FOO 1 \
          // note \)"), style), dedent(R"(
        `define FOO 1 \
          // note \
    )"));
    // clang-format on
}

TEST(NewlineAtEndOfFile, LineCommentOutsideMacro) {
    const auto style = getDefaultStyle();

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(
        `define FOO 1
        // note \


    )"), style), dedent(R"(
        `define FOO 1
        // note \
    )"));
    // clang-format on
}

TEST(NewlineAtEndOfFile, LineContinuation) {
    const auto style = getDefaultStyle();

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(
        `define FOO 1 \


    )"), style), dedent(R"(
        `define FOO 1 \
    )"));
    // clang-format on
}

TEST(NewlineAtEndOfFile, Removes) {
    auto style = getDefaultStyle();
    style.NewlineAtEndOfFile = false;

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(
        module foo;
        endmodule
    )"), style), dedent(R"(
        module foo;
        endmodule)"));
    // clang-format on
}

TEST(NewlineAtEndOfFile, UnterminatedBackslash) {
    const auto style = getDefaultStyle();

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(
        `define FOO 1 \)"), style), dedent(R"(
        `define FOO 1 \)"));
    // clang-format on
}

TEST(NewlineAtEndOfFile, WhitespaceAfterBackslash) {
    const auto style = getDefaultStyle();

    // clang-format off
    EXPECT_EQ(reformat(dedent(R"(
        `define FOO 1 \)" "  "), style), dedent(R"(
        `define FOO 1 \)" " " R"(
    )"));
    // clang-format on
}

// clang-format off
TEST(OneLineFormatOffRegex, SkipsMatchingLine) {
    auto style = getDefaultStyle();
    style.OneLineFormatOffRegex = ".*STATE_.*";

    EXPECT_EQ(reformat(dedent(R"(
        module foo;
        assign x = STATE_RESET;
        assign y = 2;
        endmodule
    )"), style), dedent(R"(
        module foo;
        assign x = STATE_RESET;
          assign y = 2;
        endmodule
    )"));
}
// clang-format on
