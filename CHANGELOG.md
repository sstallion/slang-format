# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- `BasedOnStyle` style option.
- `NewlineAtEndOfFile` style option, enabled by default. The newline of a line
  continuation at the end of a file is kept, and none is added after a bare
  backslash.

### Changed

- `ContinuationIndentWidth` and `ParameterPortListIndentWidth` keep the values
  of the base style unless the configuration sets a width they derive from.
- `OneStatementPerLine` places end keywords of design units, generate blocks,
  generate regions, and case statements on their own lines, and splits the
  members of generate constructs and the items of case statements.
- `OneStatementPerLine` splits classes, functions, and tasks, and places end
  keywords on their own lines even when the body is empty.
- `default:` is no longer followed by a line break before a generate block.
- Unknown options, unknown values of enumerated options, and duplicate options
  in configuration files are reported as errors instead of being ignored.
- Configuration errors name the option and its line and column in the file.
- `CompactControlStatements` applies to `for` and `do` loops.
- `OneStatementPerLine` keeps an empty statement body on the line of its
  header.
- Every statement at the depth of an alignment group breaks the group, whether
  or not it spans several lines.
- Wrapped arguments and closing parentheses are indented relative to the line
  that opened the argument list.
- Trailing whitespace is removed from every line, including comments, macro
  usages, and `slang-format off` regions, but not from triple-quoted strings.
- Empty lines at the start and end of a file are removed.

### Removed

- `CompactConditionals` configuration alias.

### Fixed

- Empty configuration files are accepted.
- `--dump-config` reports invalid configuration files instead of aborting.
- Range colons padded by `AlignConsecutivePackedDimensions` are no longer taken
  for spaced colons under `RangeSpacing: MatchSource`.
- Operators at the start of a line keep the space after them.
- Block comments followed by code are no longer treated as trailing comments.
- The space after the direction of an explicit ANSI port is kept.
- Tokens skipped by the parser are printed verbatim instead of being dropped.
- Packed dimensions of user-defined types are spaced like those of built-in
  types, and selects inside dimensions are spaced as expressions.
- No space is inserted between an opening delimiter and a packed dimension.
- Declarations of user-defined types, and declarations whose data type follows
  `var` or a net type, are aligned.
- Comments before inserted line breaks stay on the current line, and line breaks
  are no longer inserted in `slang-format off` regions.
- Generate blocks starting on the line after a case label are indented level
  with the label.
- Macro usages are printed in place of their expansions, so multi-token and
  empty expansions no longer leak into or remove code from the output.
- Comments inside macro bodies are kept, and spaced as trailing comments.
- A line after a comment ending in a backslash in a macro body keeps its
  indentation.
- Code after a block comment that starts a line is separated by a space.
- A comment after the only top-level item of a file starts at the top level.
- Line breaks around argument lists are no longer duplicated with
  `AlignAfterOpenParen` set to `AlwaysBreak` or `BlockIndent`.
- With `AlignAfterOpenParen: Align`, arguments after a line break right after
  the opening parenthesis use the continuation indentation.
- Generate blocks starting on the line after an `if`, `else`, or `for` header
  are indented level with the header.
- Generate members without a block after an `if`, `else`, or `for` header are
  indented one level.
- The body of a `wait` statement is indented like other statement bodies.
- The space between a label and `begin` after a loop header is kept.
- A semicolon or comma that starts a line is indented.
- Declaration alignment no longer depends on whether packed dimension alignment
  is enabled.
- Packed dimension alignment finds the range colon instead of the first colon,
  so scoped names, nested ranges, and conditional operators are kept intact.
- Spaces are no longer dropped where joining two tokens would change how they
  are lexed, and a space is kept before and after an escaped identifier.
- Swapping dimension bounds no longer leaves the range colon referring to freed
  memory.
- The space or tab after a backslash at the end of a line is no longer removed,
  which made the backslash continue the line.

## [0.4.0] - 2026-10-17

### Added

- `--no-config` and `--no-ignored` command-line flags.
- `AlignAfterOpenParen` style option.
- `AlignConsecutivePortConnections` style option.
- `BinPackArguments` style option.
- `ColumnLimit` style option.
- `CompactConditionals` style option.
- `CompactTimeUnits` style option.
- `LineEnding` style option.
- `MaxPadding` alignment option.
- `MinPadding` alignment option.
- `OneStatementPerLine` style option.
- `RangeSpacing` style option.
- `RemoveEmptyLines` style option.
- `SpaceAfterAlways` style option.
- `SpaceAfterCaseColon` style option.
- `SpaceAfterComma` style option.
- `SpaceAfterParens` style option.
- `SpaceAfterSemicolon` style option.
- `SpaceAroundOperators` style option.
- `SpaceBeforeCaseColon` style option.
- `SpaceBeforeParameterList` style option.
- `SpaceBeforeParens` style option.
- `SpaceBeforePortList` style option.
- `SpacesBeforeTrailingComments` style option.
- `SpacesInBraces` style option.
- `SpacesInBrackets` style option.
- `SpacesInParens` style option.
- Verible `verilog_format` pragma compatibility.

### Changed

- Changed `IndentCaseItem` default to `false`.
- Changed default style to match Verible defaults.

## [0.3.0] - 2026-09-03

### Added

- `BreakBeforeAlways` style option.
- `BreakBeforeFunction` style option.
- `BreakBeforeInitial` style option.
- `BreakBeforeSpecifyBlock` style option.
- `BreakBeforeTask` style option.
- `EventSeparator` style option.
- `InsertParens` style option.
- `PackedDimensionBounds` style option.
- `UnpackedDimensionBounds` style option.

### Changed

- Refactored codebase for readability.

## [0.2.0] - 2026-08-29

### Added

- `AlignConsecutiveAssignments` style option.
- `AlignConsecutiveDeclarations` style option.
- `AlignConsecutivePackedDimensions` style option.
- `AlignConsecutiveTimingControls` style option.
- `AlignTrailingComments` style option.

### Changed

- Updated help text and usage.

## [0.1.0] - 2026-08-28

Initial release

[Unreleased]: https://github.com/sstallion/slang-format/compare/v0.4.0...HEAD
[0.4.0]: https://github.com/sstallion/slang-format/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/sstallion/slang-format/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/sstallion/slang-format/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/sstallion/slang-format/releases/tag/v0.1.0
