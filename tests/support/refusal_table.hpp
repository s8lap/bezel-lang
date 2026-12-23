// A table of programs the compiler must refuse, each with one diagnostic.
#pragma once

#include <regex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace bezel::test {

// The labels of the programs that are not refused with exactly one error, one
// that carries `needle`: empty when every program is. `runAot` returns the
// compiler's whole output as one diagnostic, so its lines are counted: an error
// line has a position and no `warning:` or `note:`.
inline std::string notRefused(
    const std::vector<std::pair<std::string, std::string>>& programs,
    const std::string& needle) {
    static const std::regex errorLine(":[0-9]+:[0-9]+: (?!warning:|note:)");
    std::string out;
    for (const auto& [label, source] : programs) {
        const auto r = runAot(source);
        int errors = 0;
        bool matched = false;
        for (const auto& d : r.diagnostics.diagnostics()) {
            std::istringstream lines(d.message);
            for (std::string line; std::getline(lines, line);) {
                if (!std::regex_search(line, errorLine)) continue;
                ++errors;
                matched |= line.find(needle) != std::string::npos;
            }
        }
        if (errors != 1 || !matched) out += label + "; ";
    }
    return out;
}

}  // namespace bezel::test
