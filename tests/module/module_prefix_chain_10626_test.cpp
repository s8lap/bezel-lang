// fix #10626 (§2.7 rule 2, v0.361): a chain headed by a PROPER PREFIX of a
// dotted module name is REFUSED — with the ordinary "unresolved identifier"
// diagnostic, at the head's own position.
//
// §2.7 rule 2 (v0.361): "Otherwise, match the longest dotted prefix of the
// chain against an imported module's full name (or the current module's). The
// remainder then resolves against that module's public declarations,
// continuing as in rule 1. A prefix matching *no* import is an error at `A`
// (naming the unresolved segment, and — when a non-imported module of that
// name is known to the build — suggesting the missing `import`)."
//
// The head of `A.Color.Red` inside `module A.B;` is `A` — a proper prefix of
// the module name `A.B`, and NOT a module name. BEFORE the fix the head's
// "unresolved identifier" was SUPPRESSED (the head looked like a module-name
// prefix), and the enclosing chain was then claimed by no module path and
// refused by none either: the program COMPILED, the initializer degraded to a
// zero value (the internal #2434 warning) and the statement emitted nothing
// (the internal #3079 warning) — a silent acceptance of a name that does not
// exist.
//
// AFTER the fix the head matches no module at all, so the ordinary
// "unresolved identifier `A`" fires — the same diagnostic, at the same
// position, an unrelated head gets (`Zzz.Color.Red` inside `module Q;`). The
// TYPE position already answered the same way ("unresolved type name `A`"),
// so the two positions agree again.
//
// The rows below are RED on the base (`r30-c1`) and GREEN with the fix.
//
// ⚠ THE CONTROLS ARE NOT ROWS HERE. The shapes the fix must NOT change — the
// correct-prefix twin (the chain CONTINUES the module path, so the remainder
// resolves against that module's declarations and the refusal is the
// module's, not the head's) and the unrelated head (the diagnostic the fixed
// case must reproduce verbatim) — are BASE-GREEN, so they are not gtest rows
// (a row that is green on the base pins nothing). They are kept under
// `corpus-candidates/` in the lane's scratch, with the spec sentence each one
// decides; the harvest lane makes them corpus cases.
//
// The ONE control that IS a row is the full-module-name spelling over a
// 200-iteration loop: it checks the leak census and the exact stdout, which a
// corpus case cannot express. It is RED under the plausible wrong fix the
// commit body names — a fix that refuses the head of EVERY chain whose head is
// a prefix of a module name, without checking that the chain continues that
// module's path (owner: r45-m154-module-prefix-chain).

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace bezel::module {

namespace {

// The issue's literal repro — the head of the chain is a proper PREFIX of
// the current module's own dotted name, and the chain does not continue that
// name's path.
const char* kIssueRepro = R"(
module A.B;
public enum Color Red, Green; end Color;
public class Program
  public static method Main(): int
    var c := A.Color.Red;               // should be: unresolved identifier `A`
    Console.WriteLine(c.ToString());
    return 0;
  end Main;
end Program;
)";

// The imported twin: the same shape with the module name IMPORTED rather
// than declared — the defect is PRE-EXISTING on the imported arm (the
// imported prefix match was never positional), and the own-module spelling
// inherits it.
const char* kImportedLibrary = R"BZ(
module A.B;
public enum Color Red, Green; end Color;
public class Lib
  public static method Main(): int
    return 0;
  end Main;
end Lib;
)BZ";

const char* kImportedEntry = R"BZ(
module App;
import A.B;
public class Program
  public static method Main(): int
    var c := A.Color.Red;
    Console.WriteLine(c.ToString());
    return 0;
  end Main;
end Program;
)BZ";

// CONTROL — the FULL module name still reaches the module's own
// declarations: §2.7 rule 2 matches "the longest dotted prefix of the chain
// against ... the current module's", so `A.B.Color.Red` names the enum
// constant `Color.Red` of the module `A.B`.
//
// The 200-iteration loop is the neighbouring rows' shape (a leak repro that
// runs once can hide under the sanitizer's noise), and the leak census is the
// one check a conformance-corpus case cannot express.
const char* kFullModuleName = R"(
module A.B;
public enum Color Red, Green; end Color;
public class Program
  public static method Main(): int
    var n := 0;
    for var i in 0..<200 do
      var c := A.B.Color.Red;
      if c = A.B.Color.Red then
        n := n + 1;
      end if;
    end for;
    Console.WriteLine(n.ToString());
    return n - 200;
  end Main;
end Program;
)";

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

// §2.7 rule 2 (v0.361): the head of the chain matches NO module, so the
// ordinary "unresolved identifier" fires, at the head's own position.
//
// BEFORE the fix: the program compiled and the initializer degraded to a zero
// value (the internal #2434 warning), the statement emitted nothing (the
// internal #3079 warning) — the chain was silently accepted.
BEZEL_TEST(module_prefix_chain_10626,
           proper_prefix_of_dotted_own_module_name_is_unresolved_spec_2_7) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "unresolved identifier `A`"));
    // The head's OWN position (line 6, column 14) — the same place an
    // unrelated head is reported.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, ":6:14: unresolved identifier `A`"));
    // The refusal is the ordinary unresolved-identifier one, NOT the module's
    // "has no public type" wording (§2.7 rule 2 names the unresolved SEGMENT).
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "has no public type"));
}

// The IMPORTED twin: the same shape with the module name imported rather
// than declared.
//
// BEFORE the fix: the same silent acceptance — the imported prefix match was
// never positional, so the head was suppressed and the chain degraded.
BEZEL_TEST(module_prefix_chain_10626,
           proper_prefix_of_dotted_imported_module_name_is_unresolved_spec_2_7) {
    std::vector<ModuleSource> mods;
    mods.push_back({"A.B", kImportedLibrary});
    mods.push_back({"App", kImportedEntry});
    JitResult r = runAotModules(mods, "App");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "unresolved identifier `A`"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "has no public type"));
}

// CONTROL — the FULL module name still reaches the module's own
// declarations: `A.B.Color.Red` names the enum constant `Color.Red`.
//
// The fix must not touch this spelling: it is the rule's own "longest dotted
// prefix ... matches the module's full name" case.
BEZEL_TEST(module_prefix_chain_10626,
           full_dotted_module_name_still_qualifies_its_own_declarations_spec_2_7) {
    JitResult r = runAot(kFullModuleName);
    didNotCrash(r, 0, std::string("200\n"));
    assertNoLeak(r);
}

}  // namespace bezel::module
