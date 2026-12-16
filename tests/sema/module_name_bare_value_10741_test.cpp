// fix #10741 (§2.7 rule 1 / rule 2, v0.361): the EXACT name of an imported
// module in a VALUE position is REFUSED — with the ordinary "unresolved
// identifier" diagnostic, at the name's own position.
//
// §2.7 rule 2 (v0.361): "Otherwise, match the longest dotted prefix of the
// chain against an imported module's full name (or the current module's). The
// remainder then resolves against that module's public declarations, continuing
// as in rule 1. A prefix matching *no* import is an error at `A` (naming the
// unresolved segment, and — when a non-imported module of that name is known
// to the build — suggesting the missing `import`)."
//
// §2.7 rule 1 (v0.361): "Resolve the leftmost segment `A` as a bare name:
// local scope, then the enclosing type's accessible members …, then the current
// module's declarations, then unambiguous imported bare names …, then import
// aliases." A module's own name is NONE of those — a module name is a
// QUALIFIER, not a name in scope.
//
// THE DEFECT. The IdentifierExpr visitor's "module-name prefix" suppression
// arm (src/sema/ExprTypecheck_Exprs.cpp) SUPPRESSED the name's "unresolved
// identifier" whenever the name was an imported module's FULL NAME — in any
// POSITION. #10540 made the CURRENT module's own name positional and #10638
// made an imported module's PROPER PREFIX positional, but the exact-name arm
// stayed position-independent, so `var c := A;` against `import A;` was
// SUPPRESSED: the program COMPILED, the initializer degraded to a zero value
// (the internal #2434 warning) and the statement emitted nothing (the
// internal #3079 warning) — exit 0, and a silent acceptance of a name that
// does not exist.
//
// AFTER the fix the exact-name arm is positional too, so a bare `A` matches
// no module: the ordinary "unresolved identifier `A`" fires, at the name's own
// position — the same diagnostic the own-module arm (#10540) and the
// proper-prefix arm (#10638) already give for the same spelling.
//
// The rows below are RED on the base (`r30-c1`) and GREEN with the fix.
//
// ⚠ THE CONTROLS ARE NOT ROWS HERE. The shapes the fix must NOT change — the
// qualified use of the imported module's name (`A.U.MkC()`), the chain that
// CONTINUES a module path, the import ALIAS's qualified use, and a bare name
// that is no module's name at all — are BASE-GREEN, so they are not gtest rows
// (a row that is green on the base pins nothing). They are kept under
// `corpus-candidates/` in the lane's scratch, with the spec sentence each one
// decides; the harvest lane makes them corpus cases.
//
// The ONE control that IS a row is the qualified use over a 200-iteration
// loop: it checks the leak census and the exact stdout, which a
// conformance-corpus case cannot express. It is RED under the plausible wrong
// fix the commit body names — a fix that refuses EVERY name that is an
// imported module's name, without reading the POSITION (the wrong fix the
// commit body names).

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The imported module the issue's repro names — `A`, so the bare `A` IS the
// imported module's FULL NAME (the exact case #10638 left open).
const char* kImportedLibrary = R"BZ(
module A;
public class U
  public static method MkC(): int
    return 7;
  end MkC;
end U;
)BZ";

// The issue's literal repro — the EXACT imported module name, in a VALUE
// position (not a chain).
const char* kIssueRepro = R"BZ(
module App;
import A;
public class Program
  public static method Main(): int
    var c := A;
    Console.WriteLine(c.ToString());
    return 0;
  end Main;
end Program;
)BZ";

// CONTROL — the imported module's name in a QUALIFIER position still reaches
// the module's own public declarations: §2.7 rule 2 matches "the longest
// dotted prefix of the chain against an imported module's full name", so
// `A.U.MkC()` names the module `A`'s class `U` and its static method.
//
// The 200-iteration loop is the neighbouring rows' shape (a leak repro that
// runs once can hide under the sanitizer's noise), and the leak census is the
// one check a conformance-corpus case cannot express.
const char* kQualifiedUse = R"BZ(
module App;
import A;
public class Program
  public static method Main(): int
    var n := 0;
    for var i in 0..<200 do
      var v := A.U.MkC();
      if v = 7 then
        n := n + 1;
      end if;
    end for;
    Console.WriteLine(n.ToString());
    return n - 200;
  end Main;
end Program;
)BZ";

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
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

}  // namespace

// §2.7 rule 1 / rule 2 (v0.361): the bare `A` matches NO module — a module's
// name is a QUALIFIER, not a name in scope (§2.7 rule 1) — so the ordinary
// "unresolved identifier" fires, at the name's own position.
//
// BEFORE the fix: the program compiled and ran (exit 0), the initializer
// degraded to a zero value (the internal #2434 warning) and the statement
// emitted nothing (the internal #3079 warning) — a silent acceptance.
BEZEL_TEST(sema_module_name_bare_value_10741,
           exact_imported_module_name_is_unresolved_spec_2_7) {
    std::vector<ModuleSource> mods;
    mods.push_back({"A", kImportedLibrary});
    mods.push_back({"App", kIssueRepro});
    JitResult r = runAotModules(mods, "App");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "unresolved identifier `A`"));
    // The name's OWN position (line 6, column 14) — the same place the
    // own-module arm and the proper-prefix arm report the same spelling.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, ":6:14: unresolved identifier `A`"));
    // The refusal is the ordinary unresolved-identifier one, NOT the module's
    // "has no public type" wording (§2.7 rule 2 names the unresolved SEGMENT).
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "has no public type"));
}

// CONTROL — the imported module's name in a QUALIFIER position still reaches
// the module's own public declarations: `A.U.MkC()` names the module `A`'s
// class `U` and its static method.
//
// The fix must not touch this spelling: it is the rule's own "longest dotted
// prefix ... matches the module's full name" case.
BEZEL_TEST(sema_module_name_bare_value_10741,
           qualified_use_of_imported_module_name_still_resolves_spec_2_7) {
    std::vector<ModuleSource> mods;
    mods.push_back({"A", kImportedLibrary});
    mods.push_back({"App", kQualifiedUse});
    JitResult r = runAotModules(mods, "App");
    didNotCrash(r, 0, std::string("200\n"));
    assertNoLeak(r);
}
