#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace fission::core {

// Looks up a named value (a user parameter), in mm or degrees.
using ValueLookup = std::function<std::optional<double>(const std::string& name)>;

// Evaluates an expression as typed into Fusion's value boxes: numbers with optional units
// (mm, cm, m, in, ft for lengths, giving mm; deg, rad for angles, giving degrees),
// parameter names, + - * / ^, parentheses, and sqrt, abs, sin, cos, tan (degrees), min,
// max, round, floor, ceil and pi. Returns nothing (with `error` set) if it does not parse
// or names something unknown.
std::optional<double> evaluate(const std::string& text, const ValueLookup& lookup, std::string* error = nullptr);

// The parameter names an expression uses.
std::vector<std::string> namesIn(const std::string& text);

// Whether `text` is just a number (no names or operators beyond a leading sign).
bool isPlainNumber(const std::string& text);

// Whether `name` can be a parameter name: a letter or _, then letters, digits or _, and
// not a unit or function name.
bool isValidName(const std::string& name);

} // namespace fission::core
