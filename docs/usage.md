# Usage                                                                 {#usage}

@tableofcontents

slang-format is a standalone tool that formats SystemVerilog source code. It can
be used to format files in place, write formatted output to standard output, or
read from standard input as part of a pipeline.

```txt
OVERVIEW: SystemVerilog code formatter

USAGE: slang-format [options] [@<file>] [<file>]...

OPTIONS:
  --dump-config       Dump configuration options to stdout and exit.
  --files <filename>  A file containing a list of files to process.
                      Blank lines and lines starting with '#' are ignored.
  -i                  Inplace edit <file>s, if specified.
  --list-ignored      List ignored files.
  --no-config         Do not search for .slang-format files.
  --no-ignored        Do not search for .slang-format-ignore files.
  -h,--help           Display available options.
  --version           Display version information and exit.
```

When invoked with one or more file arguments, slang-format formats each file and
writes the result to standard output unless `-i` is specified to edit files in
place.

If a file argument is prefixed with `@`, it is treated as a response file
containing a list of paths to process, one per line. Blank lines and lines
starting with `#` are ignored. A file argument of `-` causes slang-format to
read from standard input.

## Configuration

slang-format reads style options from a YAML configuration file named
`.slang-format` or `_slang-format`. When formatting a file, slang-format
searches for configuration starting from the directory containing the source
file and walks up the directory hierarchy to the filesystem root. The first file
found is used; default settings are applied when none is found. To disable
configuration file lookup entirely, pass `--no-config`.

The configuration file uses the format:

```yaml
key1: value1
key2: value2
# A comment.
...
```

An example of a configuration file:

```yaml
IndentWidth: 4
MaxEmptyLinesToKeep: 2
```

A configuration file may start from a predefined style by naming it with
`BasedOnStyle`; any options that follow override the predefined values:

```yaml
BasedOnStyle: Default
IndentWidth: 4
```

To generate a configuration file from the current defaults, issue:

```sh
slang-format --dump-config > .slang-format
```

An invalid configuration file is reported with the line and column of the
error, the name of the option, and the expected value, and slang-format exits
with status 1. Unknown options and values are invalid, including those
introduced by a later version of slang-format, and so are options that are set
more than once:

```shell-session
$ slang-format --dump-config
slang-format: /path/to/.slang-format:3:14: invalid value for IndentWidth: expected an unsigned integer, got '-1'
```

See [Style Options](@ref style-options) for a complete list of supported options.

## Ignoring Files

slang-format supports `.slang-format-ignore` or `_slang-format-ignore` files to
make the formatter ignore files. To disable ignore file lookup entirely, pass
`--no-ignored`.

The ignore file uses the format:

- A blank line is skipped.
- Leading and trailing spaces of a line are trimmed.
- A line starting with a hash (`#`) is a comment.
- A non-comment line is a single pattern.
- The slash (`/`) is used as the directory separator.
- Patterns are relative to the directory of the `.slang-format-ignore` file.
- Patterns follow the rules specified in [POSIX 2.13.1, 2.13.2, and Rule 1 of
  2.13.3][1].
- Both `**` (Bash globstar) and `...` ([LRM 33.3.1][2]) are supported for
  recursive directory matching.
- A pattern is negated if it starts with a bang (`!`).

Use `--list-ignored` to see which files would be ignored:

```sh
slang-format --list-ignored *.sv
```

[1]: https://pubs.opengroup.org/onlinepubs/9699919799/utilities/V3_chap02.html#tag_18_13
[2]: https://ieeexplore.ieee.org/document/10458102
