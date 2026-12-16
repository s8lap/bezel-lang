// fix #10668 (§19.3 / §2.7 rule 2, v0.361): a qualified `case` pattern whose
// HEAD names nothing is REFUSED — with the ordinary "unresolved identifier"
// diagnostic, at the head's own position.
//
// §19.3 (v0.361): "A destructuring head — positional or named, at the top of a
// pattern or nested in one — that resolves to nothing, neither to a type
// (§2.7) nor to a case or constant through the prefix omission of §19.8 and
// §35.5, is a compile error naming the unresolved name, as a bare identifier
// head that names neither a type nor a constant is (A.7); another module's
// alias is such a name (§27.8). An unresolved head is never a silently
// non-matching pattern."
//
// §2.7 rule 2 (v0.361): "Otherwise, match the longest dotted prefix of the
// chain against an imported module's full name (or the current module's). The
// remainder then resolves against that module's public declarations, continuing
// as in rule 1. A prefix matching *no* import is an error at `A` (naming the
// unresolved segment, and — when a non-imported module of that name is known
// to the build — suggesting the missing `import`)."
//
// THE DEFECT. A qualified `case` pattern's head is a CHAIN HEAD (§2.7's table:
// "a qualified pattern without an argument list, which A.7 reads by what it
// resolves to, stays a chain head"), so it resolves by §2.7's rules — but the
// pattern's constants are NOT visited for an ENUM scrutinee ("Enum-constant
// patterns over an enum scrutinee are excluded … resolved by name against the
// scrutinee enum in codegen"), and `checkTopLevelNamedPattern` checked a
// QUALIFIED name only for the "different value type" reject. The head was
// therefore never resolved AT ALL: `Zzz.Color.Red` was admitted, and codegen's
// `enumConstantOfPatternExpr` matched the arm by its LAST segment (`Red`)
// against the scrutinee enum — the program COMPILED and RAN, printing the
// value the silently non-matching arm's body wrote (2), with no diagnostic.
//
// AFTER the fix the head resolves through §2.7's rules — rule 1 (a bare name:
// a type in scope, an unambiguous imported bare name, a nested type of the
// enclosing type), rule 2 (a module qualifier: an imported module's full
// name, the current module's own name, or a proper prefix of one that the
// chain continues) — plus §2.2's import alias. A head that names NOTHING is
// an "unresolved identifier" at the head's own position, the same diagnostic
// the identical EXPRESSION-position chain gets (#10626).
//
// The rows below are RED on the base (`r30-c1`) and GREEN with the fix.
//
// ⚠ THE CONTROLS ARE NOT ROWS HERE. The shapes the fix must NOT change — the
// real qualified pattern (`Color.Green`), the enclosing type's nested enum
// (`Outer.Inner.Green`), the always-available stdlib enum
// (`DayOfWeek.Sunday`), the current module's own name as a qualifier
// (`M.Col.Green`), the imported module's (`Lib.Col.Green`) and the import
// alias's (`L.Col.Green`) — are BASE-GREEN, so they are not gtest rows (a row
// that is green on the base pins nothing). They are kept under
// `corpus-candidates/` in the lane's scratch, with the spec sentence each one
// decides; the harvest lane makes them corpus cases.
//
// The ONE control that IS a row is the real qualified pattern over a
// 200-iteration loop: it checks the leak census and the exact stdout, which a
// conformance-corpus case cannot express. It is RED under the plausible wrong
// fix the commit body names — a fix that refuses EVERY qualified pattern head
// (the module-qualifier test without §2.7 rule 1's "the head names a type"
// arm).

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

namespace {

// The issue's literal repro — the pattern's head names NOTHING, and the arm
// matched the scrutinee enum's constant by its LAST segment.
const char* kIssueRepro = R"(
module Q;
public enum Color Red, Green; end Color;
public class Program
  public static method Main(): int
    var c := Color.Green;
    var n := 0;
    case c of
      Zzz.Color.Red => n := 1,
      Zzz.Color.Green => n := 2
    end case;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)";

// The §2.7-rule-2 twin: the head is a PROPER PREFIX of the imported module
// name `A.B`, and the chain does NOT continue that name's path — so the head
// matches no module, and §2.7 rule 2 makes it "an error at `A`". The
// identical EXPRESSION-position chain is refused since #10626.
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
    var c := Color.Green;
    var n := 0;
    case c of
      A.Color.Red => n := 1,
      A.Color.Green => n := 2
    end case;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)BZ";

// The ALTERNATIVE-LIST twin of the issue's repro: a `|`-joined list's
// members are folded by the parser into single-constant ConstantPatterns
// (§A.7), so the head is never resolved there either.
const char* kAltListRepro = R"(
module Q;
public enum Color Red, Green; end Color;
public class Program
  public static method Main(): int
    var c := Color.Green;
    var n := 0;
    case c of
      Zzz.Color.Red | Zzz.Color.Green => n := 2
    end case;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)";

// CONTROL — the REAL qualified pattern still reaches the enum's constant:
// §2.7 rule 1 resolves the head `Color` as a bare name (the current module's
// declarations), and the chain continues against that type's members.
//
// The 200-iteration loop is the neighbouring rows' shape (a leak repro that
// runs once can hide under the sanitizer's noise), and the leak census is the
// one check a conformance-corpus case cannot express.
const char* kRealQualifiedPattern = R"(
module Q;
public enum Color Red, Green; end Color;
public class Program
  public static method Main(): int
    var c := Color.Green;
    var n := 0;
    for var i in 0..<200 do
      case c of
        Color.Red => n := n + 1,
        Color.Green => n := n + 1
      end case;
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

// §19.3 (v0.361): "An unresolved head is never a silently non-matching
// pattern" — the head `Zzz` names no type, no case or constant, no module
// and no alias, so the pattern is a compile error naming the unresolved name.
//
// BEFORE the fix: the program compiled and RAN, printing `2` — the arm matched
// the scrutinee enum's `Green` by its LAST segment, with no diagnostic.
BEZEL_TEST(sema_case_pattern_qualified_head_10668,
           qualified_pattern_head_naming_nothing_is_unresolved_spec_19_3) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "unresolved identifier `Zzz`"));
    // The head's OWN position (line 9, column 7) — the same place an
    // unrelated head is reported.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, ":9:7: unresolved identifier `Zzz`"));
}

// The §2.7-rule-2 twin: the head `A` is a proper prefix of the imported
// module name `A.B` and the chain does NOT continue that name's path, so the
// head matches no module and §2.7 rule 2 makes it "an error at `A`".
//
// BEFORE the fix: the same silent acceptance — the arm matched by its last
// segment and the program ran.
BEZEL_TEST(sema_case_pattern_qualified_head_10668,
           qualified_pattern_head_that_continues_no_module_path_is_unresolved_spec_2_7) {
    std::vector<ModuleSource> mods;
    mods.push_back({"A.B", kImportedLibrary});
    mods.push_back({"App", kImportedEntry});
    JitResult r = runAotModules(mods, "App");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "unresolved identifier `A`"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "has no public type"));
}

// The ALTERNATIVE-LIST twin: a `|`-joined list's members are folded by the
// parser into single-constant ConstantPatterns (§A.7), so the head is never
// resolved there either — the same silent acceptance.
//
// BEFORE the fix: the program compiled and ran, printing `2`.
BEZEL_TEST(sema_case_pattern_qualified_head_10668,
           alternative_list_pattern_head_naming_nothing_is_unresolved_spec_19_3) {
    JitResult r = runAot(kAltListRepro);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "unresolved identifier `Zzz`"));
}

// CONTROL — the REAL qualified pattern still matches the enum's constant:
// §2.7 rule 1 resolves the head `Color` as a bare name, and the chain
// continues against that type's members.
//
// The fix must not touch this spelling: it is the rule's own "type-wins" case.
BEZEL_TEST(sema_case_pattern_qualified_head_10668,
           real_qualified_pattern_still_matches_spec_2_7) {
    JitResult r = runAot(kRealQualifiedPattern);
    didNotCrash(r, 0, std::string("200\n"));
    assertNoLeak(r);
}
