// Copyright 2026 Steven Stallion
// SPDX-License-Identifier: MIT

#include "ConfigFile.h"
#include "FileLoader.h"
#include "slang/format/Style.h"
#include "slang/format/styles/Default.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <yaml-cpp/emitter.h>
#include <yaml-cpp/emittermanip.h>
#include <yaml-cpp/mark.h>
#include <yaml-cpp/node/type.h>
#include <yaml-cpp/yaml.h>

using namespace slang::format;
using namespace std::literals;

namespace {

constexpr std::array<std::string_view, 2> ConfigFileNames{
    ".slang-format",
    "_slang-format",
};

using StyleFactory = Style (*)();

constexpr std::array PredefinedStyles{
    std::pair<std::string_view, StyleFactory>{"Default"sv, &getDefaultStyle},
};

bool equalsInsensitive(std::string_view lhs, std::string_view rhs) {
    constexpr auto toLower = [](unsigned char c) { return std::tolower(c); };
    return std::ranges::equal(lhs, rhs, {}, toLower, toLower);
}

/// Returns the factory for the predefined style named @p name, or nullptr if no such style exists.
StyleFactory findPredefinedStyle(std::string_view name) {
    const auto it = std::ranges::find_if(PredefinedStyles, [&](const auto& entry) {
        return equalsInsensitive(entry.first, name);
    });
    return it != PredefinedStyles.end() ? it->second : nullptr;
}

constexpr std::string_view toString(ParenAlignmentStyle style) {
    switch (style) {
        case ParenAlignmentStyle::Align:
            return "Align";
        case ParenAlignmentStyle::AlwaysBreak:
            return "AlwaysBreak";
        case ParenAlignmentStyle::BlockIndent:
            return "BlockIndent";
        case ParenAlignmentStyle::DontAlign:
            return "DontAlign";
    }
    return "Align";
}

constexpr std::string_view toString(BlockBreakStyle style) {
    switch (style) {
        case BlockBreakStyle::Always:
            return "Always";
        case BlockBreakStyle::Never:
            return "Never";
        case BlockBreakStyle::OnlyMultiline:
            return "OnlyMultiline";
    }
    return "Never";
}

constexpr std::string_view toString(DimensionBoundsStyle style) {
    switch (style) {
        case DimensionBoundsStyle::LSBFirst:
            return "LSBFirst";
        case DimensionBoundsStyle::MSBFirst:
            return "MSBFirst";
        case DimensionBoundsStyle::Preserve:
            return "Preserve";
    }
    return "Preserve";
}

constexpr std::string_view toString(EventSeparatorStyle style) {
    switch (style) {
        case EventSeparatorStyle::Comma:
            return "Comma";
        case EventSeparatorStyle::Or:
            return "Or";
        case EventSeparatorStyle::Preserve:
            return "Preserve";
    }
    return "Preserve";
}

constexpr std::string_view toString(LineEndingStyle style) {
    switch (style) {
        case LineEndingStyle::CRLF:
            return "CRLF";
        case LineEndingStyle::DeriveCRLF:
            return "DeriveCRLF";
        case LineEndingStyle::DeriveLF:
            return "DeriveLF";
        case LineEndingStyle::LF:
            return "LF";
    }
    return "DeriveLF";
}

constexpr std::string_view toString(RangeSpacingStyle style) {
    switch (style) {
        case RangeSpacingStyle::Always:
            return "Always";
        case RangeSpacingStyle::MatchSource:
            return "MatchSource";
        case RangeSpacingStyle::Never:
            return "Never";
        case RangeSpacingStyle::Preserve:
            return "Preserve";
    }
    return "MatchSource";
}

constexpr std::array AllBlockBreakStyles{BlockBreakStyle::Always, BlockBreakStyle::Never,
                                         BlockBreakStyle::OnlyMultiline};
constexpr std::array AllParenAlignmentStyles{ParenAlignmentStyle::Align,
                                             ParenAlignmentStyle::AlwaysBreak,
                                             ParenAlignmentStyle::BlockIndent,
                                             ParenAlignmentStyle::DontAlign};
constexpr std::array AllDimensionBoundsStyles{DimensionBoundsStyle::LSBFirst,
                                              DimensionBoundsStyle::MSBFirst,
                                              DimensionBoundsStyle::Preserve};
constexpr std::array AllEventSeparatorStyles{EventSeparatorStyle::Comma, EventSeparatorStyle::Or,
                                             EventSeparatorStyle::Preserve};
constexpr std::array AllLineEndingStyles{LineEndingStyle::CRLF, LineEndingStyle::DeriveCRLF,
                                         LineEndingStyle::DeriveLF, LineEndingStyle::LF};
constexpr std::array AllRangeSpacingStyles{RangeSpacingStyle::Always,
                                           RangeSpacingStyle::MatchSource, RangeSpacingStyle::Never,
                                           RangeSpacingStyle::Preserve};

/// An invalid configuration value, reported at its position in the configuration document.
class ConfigError : public std::runtime_error {
public:
    ConfigError(const YAML::Mark& mark, const std::string& message) :
        std::runtime_error(std::to_string(mark.line + 1) + ":" + std::to_string(mark.column + 1) +
                           ": " + message) {}
};

/// Describes the value of @p node for error messages.
std::string describe(const YAML::Node& node) {
    switch (node.Type()) {
        case YAML::NodeType::Map:
            return "a mapping";
        case YAML::NodeType::Sequence:
            return "a sequence";
        case YAML::NodeType::Scalar:
            return "'" + node.Scalar() + "'";
        default:
            return "an empty value";
    }
}

/// Throws a ConfigError for the value of option @p name, which is not @p expected.
[[noreturn]] void invalidValue(const YAML::Node& node, const std::string& name,
                               std::string_view expected) {
    throw ConfigError(node.Mark(), "invalid value for " + name + ": expected " +
                                       std::string{expected} + ", got " + describe(node));
}

/// Converts the value of option @p name, reporting @p expected if the conversion fails.
template<typename T>
T convert(const YAML::Node& node, const std::string& name, std::string_view expected) {
    try {
        return node.as<T>();
    }
    catch (const YAML::BadConversion&) {
        invalidValue(node, name, expected);
    }
}

/// A mapping of the configuration document that records the keys read from it, so that the keys
/// that are not options can be reported.
class Mapping {
public:
    Mapping(const YAML::Node& node, std::string name) : node(node), name(std::move(name)) {}

    /// Returns the value of option @p key, or an undefined node if it is not set.
    YAML::Node operator[](std::string_view key) {
        known.emplace_back(key);
        return std::as_const(node)[key];
    }

    /// Returns the name of option @p key, qualified by the name of this mapping if any.
    std::string optionName(std::string_view key) const {
        return name.empty() ? std::string{key} : name + "." + std::string{key};
    }

    /// Throws a ConfigError for the first key that is not an option or that repeats a previous key.
    void checkKeys() const {
        std::vector<std::string> seen;
        for (const auto& entry : node) {
            const auto& key = entry.first.Scalar();
            if (std::ranges::find(known, key) == known.end()) {
                throw ConfigError(entry.first.Mark(), "unknown option " + optionName(key));
            }

            // yaml-cpp keeps every entry of a mapping, but a lookup returns the first one.
            if (std::ranges::find(seen, key) != seen.end()) {
                throw ConfigError(entry.first.Mark(), "duplicate option " + optionName(key));
            }

            seen.push_back(key);
        }
    }

private:
    YAML::Node node;
    std::string name;
    std::vector<std::string> known;
};

/// Returns the mapping of struct option @p key in @p parent, if it is set.
std::optional<Mapping> findMapping(Mapping& parent, std::string_view key) {
    const auto node = parent[key];
    if (!node) {
        return std::nullopt;
    }

    if (!node.IsMap()) {
        invalidValue(node, parent.optionName(key), "a mapping");
    }

    return Mapping{node, parent.optionName(key)};
}

template<typename T, size_t N>
void parseEnum(Mapping& node, std::string_view key, T& target, const std::array<T, N>& values) {
    const auto v = node[key];
    if (!v) {
        return;
    }

    std::string expected = "one of";
    std::string_view separator = " ";
    for (const auto value : values) {
        expected += separator;
        expected += toString(value);
        separator = ", ";
    }

    const auto text = convert<std::string>(v, node.optionName(key), expected);
    const auto it = std::ranges::find_if(values, [&](T value) { return toString(value) == text; });
    if (it == values.end()) {
        invalidValue(v, node.optionName(key), expected);
    }

    target = *it;
}

void parseBool(Mapping& node, std::string_view key, bool& target) {
    if (auto v = node[key]) {
        target = convert<bool>(v, node.optionName(key), "true or false");
    }
}

void parseUnsigned(Mapping& node, std::string_view key, unsigned& target) {
    if (auto v = node[key]) {
        target = convert<unsigned>(v, node.optionName(key), "an unsigned integer");
    }
}

void parseString(Mapping& node, std::string_view key, std::string& target) {
    if (auto v = node[key]) {
        target = convert<std::string>(v, node.optionName(key), "a string");
    }
}

void parseAlignConsecutive(Mapping& parent, std::string_view key, AlignConsecutiveStyle& config) {
    auto mapping = findMapping(parent, key);
    if (!mapping) {
        return;
    }

    auto& node = *mapping;
    parseBool(node, "Enabled", config.Enabled);
    parseBool(node, "AcrossComments", config.AcrossComments);
    parseBool(node, "AcrossEmptyLines", config.AcrossEmptyLines);
    parseBool(node, "AcrossParameterPortList", config.AcrossParameterPortList);
    parseBool(node, "AlignColon", config.AlignColon);
    parseBool(node, "InferFromSource", config.InferFromSource);
    parseUnsigned(node, "MaxPadding", config.MaxPadding);
    parseUnsigned(node, "MinPadding", config.MinPadding);
    parseBool(node, "PadLeft", config.PadLeft);
    parseBool(node, "PadRight", config.PadRight);

    node.checkKeys();
}

void parseInsertBeginEnd(Mapping& parent, std::string_view key, InsertBeginEndStyle& config) {
    auto mapping = findMapping(parent, key);
    if (!mapping) {
        return;
    }

    auto& node = *mapping;
    parseBool(node, "Enabled", config.Enabled);
    parseBool(node, "AlwaysStatements", config.AlwaysStatements);
    parseBool(node, "ControlStatements", config.ControlStatements);
    parseBool(node, "InitialStatements", config.InitialStatements);

    node.checkKeys();
}

void parseInsertParens(Mapping& parent, std::string_view key, InsertParensStyle& config) {
    auto mapping = findMapping(parent, key);
    if (!mapping) {
        return;
    }

    auto& node = *mapping;
    parseBool(node, "Delays", config.Delays);
    parseBool(node, "ExpressionEvents", config.ExpressionEvents);
    parseBool(node, "ImplicitEvents", config.ImplicitEvents);
    parseBool(node, "NamedEvents", config.NamedEvents);

    node.checkKeys();
}

void parseSpaceAfterBrackets(Mapping& parent, std::string_view key,
                             SpaceAfterBracketsStyle& config) {
    auto mapping = findMapping(parent, key);
    if (!mapping) {
        return;
    }

    auto& node = *mapping;
    parseBool(node, "PackedDimensions", config.PackedDimensions);
    parseBool(node, "UnpackedDimensions", config.UnpackedDimensions);

    node.checkKeys();
}

void parseSpaceAfterParens(Mapping& parent, std::string_view key, SpaceAfterParensStyle& config) {
    auto mapping = findMapping(parent, key);
    if (!mapping) {
        return;
    }

    auto& node = *mapping;
    parseBool(node, "ControlStatements", config.ControlStatements);
    parseBool(node, "EventControls", config.EventControls);

    node.checkKeys();
}

void parseSpaceBeforeBrackets(Mapping& parent, std::string_view key,
                              SpaceBeforeBracketsStyle& config) {
    auto mapping = findMapping(parent, key);
    if (!mapping) {
        return;
    }

    auto& node = *mapping;
    parseBool(node, "PackedDimensions", config.PackedDimensions);
    parseBool(node, "UnpackedDimensions", config.UnpackedDimensions);

    node.checkKeys();
}

void parseSpaceBeforeParens(Mapping& parent, std::string_view key, SpaceBeforeParensStyle& config) {
    auto mapping = findMapping(parent, key);
    if (!mapping) {
        return;
    }

    auto& node = *mapping;
    parseBool(node, "ControlStatements", config.ControlStatements);
    parseBool(node, "ParameterList", config.ParameterList);
    parseBool(node, "PortList", config.PortList);

    node.checkKeys();
}

struct AlignConsecutiveFields {
    bool acrossParameterPortList = false;
    bool alignColon = false;
    bool inferFromSource = false;
    bool maxPadding = false;
    bool minPadding = false;
    bool padLeftRight = false;
};

void emitAlignConsecutive(YAML::Emitter& out, const AlignConsecutiveStyle& config,
                          AlignConsecutiveFields fields) {
    out << YAML::BeginMap;
    out << YAML::Key << "Enabled" << YAML::Value << config.Enabled;
    out << YAML::Key << "AcrossComments" << YAML::Value << config.AcrossComments;
    out << YAML::Key << "AcrossEmptyLines" << YAML::Value << config.AcrossEmptyLines;
    if (fields.acrossParameterPortList) {
        out << YAML::Key << "AcrossParameterPortList" << YAML::Value
            << config.AcrossParameterPortList;
    }
    if (fields.alignColon) {
        out << YAML::Key << "AlignColon" << YAML::Value << config.AlignColon;
    }
    if (fields.inferFromSource) {
        out << YAML::Key << "InferFromSource" << YAML::Value << config.InferFromSource;
    }
    if (fields.maxPadding) {
        out << YAML::Key << "MaxPadding" << YAML::Value << config.MaxPadding;
    }
    if (fields.minPadding) {
        out << YAML::Key << "MinPadding" << YAML::Value << config.MinPadding;
    }
    if (fields.padLeftRight) {
        out << YAML::Key << "PadLeft" << YAML::Value << config.PadLeft;
        out << YAML::Key << "PadRight" << YAML::Value << config.PadRight;
    }
    out << YAML::EndMap;
}

void emitInsertBeginEnd(YAML::Emitter& out, const InsertBeginEndStyle& config) {
    out << YAML::BeginMap;
    out << YAML::Key << "Enabled" << YAML::Value << config.Enabled;
    out << YAML::Key << "AlwaysStatements" << YAML::Value << config.AlwaysStatements;
    out << YAML::Key << "ControlStatements" << YAML::Value << config.ControlStatements;
    out << YAML::Key << "InitialStatements" << YAML::Value << config.InitialStatements;
    out << YAML::EndMap;
}

void emitInsertParens(YAML::Emitter& out, const InsertParensStyle& config) {
    out << YAML::BeginMap;
    out << YAML::Key << "Delays" << YAML::Value << config.Delays;
    out << YAML::Key << "ExpressionEvents" << YAML::Value << config.ExpressionEvents;
    out << YAML::Key << "ImplicitEvents" << YAML::Value << config.ImplicitEvents;
    out << YAML::Key << "NamedEvents" << YAML::Value << config.NamedEvents;
    out << YAML::EndMap;
}

void emitSpaceAfterBrackets(YAML::Emitter& out, const SpaceAfterBracketsStyle& config) {
    out << YAML::BeginMap;
    out << YAML::Key << "PackedDimensions" << YAML::Value << config.PackedDimensions;
    out << YAML::Key << "UnpackedDimensions" << YAML::Value << config.UnpackedDimensions;
    out << YAML::EndMap;
}

void emitSpaceAfterParens(YAML::Emitter& out, const SpaceAfterParensStyle& config) {
    out << YAML::BeginMap;
    out << YAML::Key << "ControlStatements" << YAML::Value << config.ControlStatements;
    out << YAML::Key << "EventControls" << YAML::Value << config.EventControls;
    out << YAML::EndMap;
}

void emitSpaceBeforeBrackets(YAML::Emitter& out, const SpaceBeforeBracketsStyle& config) {
    out << YAML::BeginMap;
    out << YAML::Key << "PackedDimensions" << YAML::Value << config.PackedDimensions;
    out << YAML::Key << "UnpackedDimensions" << YAML::Value << config.UnpackedDimensions;
    out << YAML::EndMap;
}

void emitSpaceBeforeParens(YAML::Emitter& out, const SpaceBeforeParensStyle& config) {
    out << YAML::BeginMap;
    out << YAML::Key << "ControlStatements" << YAML::Value << config.ControlStatements;
    out << YAML::Key << "ParameterList" << YAML::Value << config.ParameterList;
    out << YAML::Key << "PortList" << YAML::Value << config.PortList;
    out << YAML::EndMap;
}

} // namespace

namespace slang::format {

std::string dumpConfig(const Style& style) {
    constexpr AlignConsecutiveFields assignFields{.acrossParameterPortList = true,
                                                  .inferFromSource = true,
                                                  .maxPadding = true,
                                                  .minPadding = true};
    constexpr AlignConsecutiveFields declFields{.acrossParameterPortList = true,
                                                .inferFromSource = true};
    constexpr AlignConsecutiveFields portListFields{.acrossParameterPortList = true};
    constexpr AlignConsecutiveFields allFields{.acrossParameterPortList = true,
                                               .alignColon = true,
                                               .inferFromSource = true,
                                               .padLeftRight = true};

    YAML::Emitter out;
    out << YAML::BeginDoc;
    out << YAML::BeginMap;
    out << YAML::Key << "AlignAfterOpenParen" << YAML::Value
        << std::string{toString(style.AlignAfterOpenParen)};
    out << YAML::Key << "AlignConsecutiveAssignments" << YAML::Value;
    emitAlignConsecutive(out, style.AlignConsecutiveAssignments, assignFields);
    out << YAML::Key << "AlignConsecutiveDeclarations" << YAML::Value;
    emitAlignConsecutive(out, style.AlignConsecutiveDeclarations, declFields);
    out << YAML::Key << "AlignConsecutivePackedDimensions" << YAML::Value;
    emitAlignConsecutive(out, style.AlignConsecutivePackedDimensions, allFields);
    out << YAML::Key << "AlignConsecutivePortConnections" << YAML::Value;
    emitAlignConsecutive(out, style.AlignConsecutivePortConnections, assignFields);
    out << YAML::Key << "AlignConsecutiveTimingControls" << YAML::Value;
    emitAlignConsecutive(out, style.AlignConsecutiveTimingControls, {});
    out << YAML::Key << "AlignTrailingComments" << YAML::Value;
    emitAlignConsecutive(out, style.AlignTrailingComments, portListFields);
    out << YAML::Key << "AllowShortConstraintBlocksOnASingleLine" << YAML::Value
        << style.AllowShortConstraintBlocksOnASingleLine;
    out << YAML::Key << "AllowShortCoverpointsOnASingleLine" << YAML::Value
        << style.AllowShortCoverpointsOnASingleLine;
    out << YAML::Key << "BinPackArguments" << YAML::Value << style.BinPackArguments;
    out << YAML::Key << "BinPackParameters" << YAML::Value << style.BinPackParameters;
    out << YAML::Key << "BinPackPortConnections" << YAML::Value << style.BinPackPortConnections;
    out << YAML::Key << "BreakAfterAlways" << YAML::Value
        << std::string{toString(style.BreakAfterAlways)};
    out << YAML::Key << "BreakAfterAssertionLabel" << YAML::Value << style.BreakAfterAssertionLabel;
    out << YAML::Key << "BreakAfterBegin" << YAML::Value << style.BreakAfterBegin;
    out << YAML::Key << "BreakAfterInitial" << YAML::Value
        << std::string{toString(style.BreakAfterInitial)};
    out << YAML::Key << "BreakBeforeAlways" << YAML::Value
        << std::string{toString(style.BreakBeforeAlways)};
    out << YAML::Key << "BreakBeforeEnd" << YAML::Value << style.BreakBeforeEnd;
    out << YAML::Key << "BreakBeforeFunction" << YAML::Value << style.BreakBeforeFunction;
    out << YAML::Key << "BreakBeforeInitial" << YAML::Value
        << std::string{toString(style.BreakBeforeInitial)};
    out << YAML::Key << "BreakBeforeSpecifyBlock" << YAML::Value << style.BreakBeforeSpecifyBlock;
    out << YAML::Key << "BreakBeforeTask" << YAML::Value << style.BreakBeforeTask;
    out << YAML::Key << "ColumnLimit" << YAML::Value << style.ColumnLimit;
    out << YAML::Key << "CompactControlStatements" << YAML::Value << style.CompactControlStatements;
    out << YAML::Key << "CompactTimeUnits" << YAML::Value << style.CompactTimeUnits;
    out << YAML::Key << "ContinuationIndentWidth" << YAML::Value << style.ContinuationIndentWidth;
    out << YAML::Key << "EventSeparator" << YAML::Value
        << std::string{toString(style.EventSeparator)};
    out << YAML::Key << "IndentCaseItem" << YAML::Value << style.IndentCaseItem;
    out << YAML::Key << "IndentWidth" << YAML::Value << style.IndentWidth;
    out << YAML::Key << "InsertBeginEnd" << YAML::Value;
    emitInsertBeginEnd(out, style.InsertBeginEnd);
    out << YAML::Key << "InsertParens" << YAML::Value;
    emitInsertParens(out, style.InsertParens);
    out << YAML::Key << "LineEnding" << YAML::Value << std::string{toString(style.LineEnding)};
    out << YAML::Key << "MaxEmptyLinesToKeep" << YAML::Value << style.MaxEmptyLinesToKeep;
    out << YAML::Key << "NewlineAtEndOfFile" << YAML::Value << style.NewlineAtEndOfFile;
    out << YAML::Key << "OneLineFormatOffRegex" << YAML::Value << style.OneLineFormatOffRegex;
    out << YAML::Key << "OneStatementPerLine" << YAML::Value << style.OneStatementPerLine;
    out << YAML::Key << "PackedDimensionBounds" << YAML::Value
        << std::string{toString(style.PackedDimensionBounds)};
    out << YAML::Key << "ParameterPortListIndentWidth" << YAML::Value
        << style.ParameterPortListIndentWidth;
    out << YAML::Key << "RangeSpacing" << YAML::Value << std::string{toString(style.RangeSpacing)};
    out << YAML::Key << "RemoveEmptyLines" << YAML::Value << style.RemoveEmptyLines;
    out << YAML::Key << "SpaceAfterAlways" << YAML::Value << style.SpaceAfterAlways;
    out << YAML::Key << "SpaceAfterBrackets" << YAML::Value;
    emitSpaceAfterBrackets(out, style.SpaceAfterBrackets);
    out << YAML::Key << "SpaceAfterCaseColon" << YAML::Value << style.SpaceAfterCaseColon;
    out << YAML::Key << "SpaceAfterComma" << YAML::Value << style.SpaceAfterComma;
    out << YAML::Key << "SpaceAfterParens" << YAML::Value;
    emitSpaceAfterParens(out, style.SpaceAfterParens);
    out << YAML::Key << "SpaceAfterSemicolon" << YAML::Value << style.SpaceAfterSemicolon;
    out << YAML::Key << "SpaceAroundOperators" << YAML::Value << style.SpaceAroundOperators;
    out << YAML::Key << "SpaceBeforeBrackets" << YAML::Value;
    emitSpaceBeforeBrackets(out, style.SpaceBeforeBrackets);
    out << YAML::Key << "SpaceBeforeCaseColon" << YAML::Value << style.SpaceBeforeCaseColon;
    out << YAML::Key << "SpaceBeforeParens" << YAML::Value;
    emitSpaceBeforeParens(out, style.SpaceBeforeParens);
    out << YAML::Key << "SpacesBeforeTrailingComments" << YAML::Value
        << style.SpacesBeforeTrailingComments;
    out << YAML::Key << "SpacesInBraces" << YAML::Value << style.SpacesInBraces;
    out << YAML::Key << "SpacesInBrackets" << YAML::Value << style.SpacesInBrackets;
    out << YAML::Key << "SpacesInParens" << YAML::Value << style.SpacesInParens;
    out << YAML::Key << "UnpackedDimensionBounds" << YAML::Value
        << std::string{toString(style.UnpackedDimensionBounds)};
    out << YAML::EndMap;
    out << YAML::EndDoc;
    return out.c_str();
}

void parseConfig(const YAML::Node& document, Style& style) {
    // An empty document (e.g. a file truncated by `--dump-config > .slang-format`) has no options.
    if (document.IsNull()) {
        return;
    }

    if (!document.IsMap()) {
        throw std::runtime_error("configuration must be a YAML mapping");
    }

    Mapping node{document, ""};
    if (const auto v = node["BasedOnStyle"]) {
        std::string expected = "one of";
        std::string_view separator = " ";
        for (const auto& [styleName, styleFactory] : PredefinedStyles) {
            expected += separator;
            expected += styleName;
            separator = ", ";
        }

        const auto name = convert<std::string>(v, "BasedOnStyle", expected);
        const auto factory = findPredefinedStyle(name);
        if (factory == nullptr) {
            invalidValue(v, "BasedOnStyle", expected);
        }

        style = factory();
    }

    parseEnum(node, "AlignAfterOpenParen", style.AlignAfterOpenParen, AllParenAlignmentStyles);
    parseAlignConsecutive(node, "AlignConsecutiveAssignments", style.AlignConsecutiveAssignments);
    parseAlignConsecutive(node, "AlignConsecutiveDeclarations", style.AlignConsecutiveDeclarations);
    parseAlignConsecutive(node, "AlignConsecutivePackedDimensions",
                          style.AlignConsecutivePackedDimensions);
    parseAlignConsecutive(node, "AlignConsecutivePortConnections",
                          style.AlignConsecutivePortConnections);
    parseAlignConsecutive(node, "AlignConsecutiveTimingControls",
                          style.AlignConsecutiveTimingControls);
    parseAlignConsecutive(node, "AlignTrailingComments", style.AlignTrailingComments);
    parseBool(node, "AllowShortConstraintBlocksOnASingleLine",
              style.AllowShortConstraintBlocksOnASingleLine);
    parseBool(node, "AllowShortCoverpointsOnASingleLine", style.AllowShortCoverpointsOnASingleLine);
    parseBool(node, "BinPackArguments", style.BinPackArguments);
    parseBool(node, "BinPackParameters", style.BinPackParameters);
    parseBool(node, "BinPackPortConnections", style.BinPackPortConnections);
    parseEnum(node, "BreakAfterAlways", style.BreakAfterAlways, AllBlockBreakStyles);
    parseBool(node, "BreakAfterAssertionLabel", style.BreakAfterAssertionLabel);
    parseBool(node, "BreakAfterBegin", style.BreakAfterBegin);
    parseEnum(node, "BreakAfterInitial", style.BreakAfterInitial, AllBlockBreakStyles);
    parseEnum(node, "BreakBeforeAlways", style.BreakBeforeAlways, AllBlockBreakStyles);
    parseBool(node, "BreakBeforeEnd", style.BreakBeforeEnd);
    parseBool(node, "BreakBeforeFunction", style.BreakBeforeFunction);
    parseEnum(node, "BreakBeforeInitial", style.BreakBeforeInitial, AllBlockBreakStyles);
    parseBool(node, "BreakBeforeSpecifyBlock", style.BreakBeforeSpecifyBlock);
    parseBool(node, "BreakBeforeTask", style.BreakBeforeTask);
    parseUnsigned(node, "ColumnLimit", style.ColumnLimit);
    parseBool(node, "CompactControlStatements", style.CompactControlStatements);
    parseBool(node, "CompactTimeUnits", style.CompactTimeUnits);
    parseEnum(node, "EventSeparator", style.EventSeparator, AllEventSeparatorStyles);
    parseBool(node, "IndentCaseItem", style.IndentCaseItem);

    // ContinuationIndentWidth and ParameterPortListIndentWidth default to preceding widths only
    // when those are set by this configuration; otherwise the base style values are kept.
    auto widthChanged = false;
    if (node["IndentWidth"]) {
        parseUnsigned(node, "IndentWidth", style.IndentWidth);
        style.ContinuationIndentWidth = style.IndentWidth;
        widthChanged = true;
    }

    if (node["ContinuationIndentWidth"]) {
        parseUnsigned(node, "ContinuationIndentWidth", style.ContinuationIndentWidth);
        widthChanged = true;
    }

    if (widthChanged) {
        style.ParameterPortListIndentWidth = style.ContinuationIndentWidth;
    }

    parseUnsigned(node, "ParameterPortListIndentWidth", style.ParameterPortListIndentWidth);

    parseInsertBeginEnd(node, "InsertBeginEnd", style.InsertBeginEnd);
    parseInsertParens(node, "InsertParens", style.InsertParens);
    parseEnum(node, "LineEnding", style.LineEnding, AllLineEndingStyles);
    parseUnsigned(node, "MaxEmptyLinesToKeep", style.MaxEmptyLinesToKeep);
    parseBool(node, "NewlineAtEndOfFile", style.NewlineAtEndOfFile);
    parseString(node, "OneLineFormatOffRegex", style.OneLineFormatOffRegex);
    parseBool(node, "OneStatementPerLine", style.OneStatementPerLine);
    parseEnum(node, "PackedDimensionBounds", style.PackedDimensionBounds, AllDimensionBoundsStyles);
    parseEnum(node, "RangeSpacing", style.RangeSpacing, AllRangeSpacingStyles);
    parseBool(node, "RemoveEmptyLines", style.RemoveEmptyLines);
    parseBool(node, "SpaceAfterAlways", style.SpaceAfterAlways);
    parseSpaceAfterBrackets(node, "SpaceAfterBrackets", style.SpaceAfterBrackets);
    parseBool(node, "SpaceAfterCaseColon", style.SpaceAfterCaseColon);
    parseBool(node, "SpaceAfterComma", style.SpaceAfterComma);
    parseSpaceAfterParens(node, "SpaceAfterParens", style.SpaceAfterParens);
    parseBool(node, "SpaceAfterSemicolon", style.SpaceAfterSemicolon);
    parseBool(node, "SpaceAroundOperators", style.SpaceAroundOperators);
    parseSpaceBeforeBrackets(node, "SpaceBeforeBrackets", style.SpaceBeforeBrackets);
    parseBool(node, "SpaceBeforeCaseColon", style.SpaceBeforeCaseColon);
    parseSpaceBeforeParens(node, "SpaceBeforeParens", style.SpaceBeforeParens);
    parseUnsigned(node, "SpacesBeforeTrailingComments", style.SpacesBeforeTrailingComments);
    parseBool(node, "SpacesInBraces", style.SpacesInBraces);
    parseBool(node, "SpacesInBrackets", style.SpacesInBrackets);
    parseBool(node, "SpacesInParens", style.SpacesInParens);
    parseEnum(node, "UnpackedDimensionBounds", style.UnpackedDimensionBounds,
              AllDimensionBoundsStyles);

    node.checkKeys();
}

Style loadConfig(const std::filesystem::path& searchDir, FileLoader loader) {
    if (!loader) {
        loader = [](const std::filesystem::path& path) -> std::optional<std::string> {
            // The file is read as written, so that errors are reported at their position in it.
            std::ifstream file{path};
            if (!file) {
                return std::nullopt;
            }

            return std::string{std::istreambuf_iterator<char>{file}, {}};
        };
    }

    auto result = findFileInHierarchy(searchDir, ConfigFileNames, loader);
    if (!result) {
        return getDefaultStyle();
    }

    auto& [path, content] = *result;
    try {
        const YAML::Node node = YAML::Load(content);
        auto style = getDefaultStyle();
        parseConfig(node, style);
        return style;
    }
    catch (const ConfigError& e) {
        throw std::runtime_error(path.string() + ":" + e.what());
    }
    catch (const YAML::Exception& e) {
        if (e.mark.is_null()) {
            throw std::runtime_error(path.string() + ": " + e.msg);
        }

        throw std::runtime_error(path.string() + ":" + std::to_string(e.mark.line + 1) + ":" +
                                 std::to_string(e.mark.column + 1) + ": " + e.msg);
    }
    catch (const std::exception& e) {
        throw std::runtime_error(path.string() + ": " + e.what());
    }
}

} // namespace slang::format
