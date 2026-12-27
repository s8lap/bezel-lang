// A table of programs the compiler must refuse, each with one diagnostic.
#pragma once

#include <regex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "support/aot_result_asserts.hpp"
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
    static const std::regex errorLine(":[0-9]+:[0-9]+: (?!warning:|note:|explicit Dispose|the closure is )");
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

// The same table, on the CHECKED oracle (`runAotChecked`: the generated code
// under AddressSanitizer + LeakSanitizer). A lane that works on disposal,
// ownership, async or iterator behaviour runs under ASan (lane contract §5),
// and this is the refusal-side twin of that rule: the program is rejected at
// compile time, so the sanitizer leg never runs, but the oracle that CARRIES
// the rejection is the checked one.
//
// The counting is shared with `notRefused` above, so the two cannot disagree
// about what "exactly one error" means.
inline std::string notRefusedChecked(
    const std::vector<std::pair<std::string, std::string>>& programs,
    const std::string& needle) {
    static const std::regex errorLine(":[0-9]+:[0-9]+: (?!warning:|note:|explicit Dispose|the closure is )");
    std::string out;
    for (const auto& [label, source] : programs) {
        const auto r = runAotChecked(source);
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

// The same table, for a program with IMPORTS: the modules are compiled in the
// order the oracle derives from their `import` declarations, and the entry
// module names the program. The checked oracle again (`runAotModulesChecked`).
inline std::string notRefusedModules(
    const std::vector<ModuleSource>& modules, const std::string& entry,
    const std::string& needle) {
    static const std::regex errorLine(":[0-9]+:[0-9]+: (?!warning:|note:|explicit Dispose|the closure is )");
    const auto r = runAotModulesChecked(modules, entry);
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
    if (errors != 1 || !matched) return "the program was not refused";
    return "";
}

// A program the compiler must accept, with what it prints. It runs on the checked oracle.
struct AcceptedProgram {
    std::string label;
    std::string source;
    std::string output;
};

// The labels of the programs that are refused, fault, leak, or print something else.
inline std::string wrongRuns(const std::vector<AcceptedProgram>& programs) {
    std::string out;
    for (const AcceptedProgram& program : programs) {
        const auto r = runAotChecked(program.source);
        if (!r.ran || checkedToolchainSkipped(r) || r.exitCode != 0 ||
            r.stdoutText != program.output)
            out += program.label + " printed `" + r.stdoutText + "`; ";
    }
    return out;
}

}  // namespace bezel::test
