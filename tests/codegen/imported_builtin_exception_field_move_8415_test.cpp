// Codegen — issue #8415's ROUND-2 repair: a built-in exception held in an
// IMPORTED MODULE's `owned` field must not be released twice.
//
// THE DEFECT (MEASURED by the review that REJECTED round 1). Round 1 taught
// the emitter to recognise a built-in exception type by EITHER of the two
// names a TypeRef can carry — the AST node, or the `importedName` of a
// headless ref (the synthetic `Exception` sema mints for a catch-arm binding,
// §31.2.1's nearest-common-base rule). But the `importedName` carrier is ALSO
// how a built-in exception type read from an IMPORTED module reaches the
// emitter, and the two are indistinguishable (a TypeRef carries no "synthetic"
// flag). The layout / disposal paths therefore began to treat an IMPORTED
// module's built-in exception type as the built-in exception:
//
//   using var h := new Holder();      // Holder is IMPORTED
//   h.E := new Exception("x");        // public owned E: Exception? := null;
//   using var e := move h.E;          // the caller releases `e` …
//
// and the HOLDER released it again — a double free (a SIGSEGV in
// `Holder$DisposeCore`). On the base the caller never released it, so the
// program was clean.
//
// THE REPAIR: the name-only recognizer is confined to the READ sites (§31.4's
// exception surface: `Message`, `StackTrace`, `CauseChain`, …; `ToString`),
// where it is needed for the catch-arm binding of §31.2.1; the LAYOUT and
// DISPOSAL paths keep the AST-node-only recognizer, so an imported module's
// built-in exception type is not the built-in exception there.
//
// THE ROWS: the imported `owned Exception?` field, and the imported
// `owned InvalidOperationException?` field (a different built-in exception
// type), each over a 200-iteration loop — a one-shot leak repro proves
// nothing (§ the lane's vacuous-oracle rules), and the double free needs the
// loop to be caught reliably.
//
// ORACLE DISCIPLINE. The rows use the CHECKED multi-module oracle
// (`runAotModulesChecked`): generated-code ASan plus LeakSanitizer. Every
// row asserts `r.ran` first and unconditionally — a double free is reported
// by the harness as `ran == false` plus a sanitizer diagnostic, and there is
// NO skip-absorbing guard (a `checkedToolchainSkipped` arm would turn a
// missing toolchain into a pass).

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and AddressSanitizer did not fire.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The importer: the holder's field is moved out into a `using var` and read.
// `field` names the holder's field, `factory` the factory that fills it.
std::string importer(const std::string& field, const std::string& factory) {
    return
        "module Main;\n"
        "import System;\n"
        "import Lib;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var n := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      using var h := new Lib.Holder();\n"
        "      h." + field + " := Lib.Mk." + factory + "(i);\n"
        "      using var e := move h." + field + ";\n"
        "      if e <> null then n := n + e.Message.Length; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The imported module: a holder with the two `owned` built-in-exception
// fields, and the factories that hand out owned built-in exceptions (the
// imported method-return shape). The importer follows it.
std::vector<ModuleSource> modules(const std::string& field,
                                  const std::string& factory) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib;\n"
                    "import System;\n"
                    "public class Holder\n"
                    "  public owned E: Exception? := null;\n"
                    "  public owned Io: InvalidOperationException? := null;\n"
                    "  public constructor() end constructor;\n"
                    "end Holder;\n"
                    "public class Mk\n"
                    "  public static method Make(i: int): owned Exception =>\n"
                    "    new Exception($\"mk{i}\");\n"
                    "  public static method MakeIo(i: int): owned "
                    "InvalidOperationException =>\n"
                    "    new InvalidOperationException($\"io{i}\");\n"
                    "end Mk;\n"});
    mods.push_back({"Main", importer(field, factory)});
    return mods;
}

// The message lengths: "mk0" … "mk199" — 3 for 0..9, 4 for 10..99, 5 for
// 100..199 — 10*3 + 90*4 + 100*5 = 890 (and the same for "io").
const char* kExpectedOut = "890\n";

}  // namespace

// The imported `owned Exception?` field, moved out into a `using var`.
//
// RED on the base (r30-c1 @ 9ccf7808e with round 1's layout change applied):
// the caller releases the instance and the HOLDER releases it again — a
// double free (a SIGSEGV in `Holder$DisposeCore`). GREEN with the repair:
// prints 890, exits 0, no sanitizer report, no leak.
BEZEL_TEST(imported_builtin_exception_field_move_8415,
           imported_owned_exception_field_moved_out_is_released_once_spec_31_1) {
    auto mods = modules("E", "Make");
    expectClean(runAotModulesChecked(std::move(mods), "Main"), 0, kExpectedOut);
}

// The imported `owned InvalidOperationException?` field — the same shape over
// a DIFFERENT built-in exception type (the recognizer is by name, so the
// second type is the second spelling of the same defect).
BEZEL_TEST(imported_builtin_exception_field_move_8415,
           imported_owned_derived_exception_field_moved_out_is_released_once_spec_31_1) {
    auto mods = modules("Io", "MakeIo");
    expectClean(runAotModulesChecked(std::move(mods), "Main"), 0, kExpectedOut);
}
