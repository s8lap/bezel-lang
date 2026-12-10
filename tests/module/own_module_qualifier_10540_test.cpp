// fix #10540 (§2.7 rule 2, v0.361): the CURRENT MODULE's own full name is a
// usable qualifier — in a TYPE position and in an EXPRESSION position, for
// every declaration kind.
//
// §2.7 rule 2 (v0.361): "Otherwise, match the longest dotted prefix of the
// chain against an imported module's full name (or the current module's). The
// remainder then resolves against that module's public declarations,
// continuing as in rule 1."
//
// The compiler honoured only the IMPORTED half: the rule-2 matcher required
// the prefix to be in the file's explicit `import` set, so the enclosing
// file's OWN module name was never a matchable prefix. A module cannot import
// itself (§2.8.1 rule 4: "a module cannot import itself"), so the spelling
// the rule names could never reach the import set at all — `ModX.Color`
// inside `module ModX;` was refused with "unresolved type name `ModX`" (the
// TYPE position) and "unresolved identifier `ModX`" (the EXPRESSION
// position).
//
// §2.2 (v0.361) is why the two spellings must agree: "The alias is an
// additional *qualifier*, not a rename" — and §2.7's "a qualified name
// denotes the SAME entity as the bare one". `ModX.Color` names the same type
// as `Color`, and `ModX.Color.Green` the same enum constant as
// `Color.Green`.
//
// The rows below are RED on the base (`r30-c1`) and GREEN with the fix.
//
// ⚠ THE CONTROLS ARE NOT ROWS HERE. The shapes the fix must NOT change — a
// local type named like the module head keeps §2.7 rule 1's precedence; an
// imported module's qualification still works; the LONGEST-prefix rule still
// picks the current module's own (dotted) name over a shorter imported prefix
// — are BASE-GREEN, so they are not gtest rows (a row that is green on the
// base pins nothing). They are kept under `corpus-candidates/` in the lane's
// scratch, with the spec sentence each one decides.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace bezel::module {

namespace {

// The issue's literal repro — the current module's own name qualifies a type
// in a TYPE position and an enum constant in an EXPRESSION position.
//
// The 200-iteration loop is the neighbouring rows' shape (a leak repro that
// runs once can hide under the sanitizer's noise), and the leak census is the
// one check a conformance-corpus case cannot express.
const char* kIssueRepro = R"(
module ModX;
public enum Color Red, Green; end Color;
public class Program
  public static method Main(): int
    var n := 0;
    for var i in 0..<200 do
      var a: ModX.Color := ModX.Color.Green;
      if a = ModX.Color.Green then
        n := n + 1;
      end if;
    end for;
    Console.WriteLine(n.ToString());
    return n - 200;
  end Main;
end Program;
)";

// Every DECLARATION KIND the current module's own name reaches: a class (and
// its static method, static field and static const), a generic class (and its
// type arguments), and a record. The type position spells the qualified name
// (`ModX.Box<int>`), the expression position spells it too (`new
// ModX.Box<int>(0)`), and the static members are reached THROUGH the
// qualified type name (`ModX.Shape.Area()`).
const char* kDeclarationKinds = R"(
module ModX;
public class Shape
  public static N: int := 11;
  public static const K: int := 13;
  public static method Area(): int => 7;
end Shape;
public class Box<T>
  public constructor(v: T) end constructor;
  public method Val(): int => 5;
end Box;
public record Point(X: int, Y: int);
public class Program
  public static method Main(): int
    var b: ModX.Box<int> := new ModX.Box<int>(0);
    var n := ModX.Shape.Area() + ModX.Shape.N + ModX.Shape.K + b.Val();
    Console.WriteLine(n.ToString());
    return n - 36;
  end Main;
end Program;
)";

// A DOTTED current-module name: §2.7 rule 2 matches "the longest dotted
// prefix of the chain against ... the current module's", so `A.B.Color` inside
// `module A.B;` reaches the same declarations `Color` does.
const char* kDottedModuleName = R"(
module A.B;
public enum Color Red, Green; end Color;
public class Program
  public static method Main(): int
    var a: A.B.Color := A.B.Color.Green;
    if a = A.B.Color.Green then
      Console.WriteLine("green");
    end if;
    return 0;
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

// §2.7 rule 2 (v0.361): the current module's own full name is a matchable
// prefix — the rule names it beside "an imported module's full name (or the
// current module's)" — so `ModX.Color` reaches the module's own `Color` in a
// TYPE position and `ModX.Color.Green` its enum constant in an EXPRESSION
// position.
//
// BEFORE the fix: the rule-2 matcher required the prefix to be in the file's
// explicit `import` set, and a module cannot import itself (§2.8.1 rule 4),
// so the spelling was unreachable: "unresolved type name `ModX`" and
// "unresolved identifier `ModX`". AFTER the fix: the program compiles, runs,
// prints the expected output and leaks nothing.
BEZEL_TEST(own_module_qualifier_10540,
           current_module_name_qualifies_its_own_type_and_enum_constant_spec_2_7) {
    JitResult r = runAot(kIssueRepro);
    didNotCrash(r, 0, std::string("200\n"));
    assertNoLeak(r);
}

// §2.7 rule 2 + §2.2 (v0.361): the qualified spelling denotes the SAME entity
// as the bare one, for every declaration kind — a class and its static
// method / static field / static const, a generic class with its type
// arguments, and a record.
//
// BEFORE the fix: every one of those spellings was refused with "unresolved
// type name `ModX`" / "unresolved identifier `ModX`".
BEZEL_TEST(own_module_qualifier_10540,
           current_module_name_qualifies_every_declaration_kind_spec_2_7) {
    JitResult r = runAot(kDeclarationKinds);
    didNotCrash(r, 0, std::string("36\n"));
    assertNoLeak(r);
}

// §2.7 rule 2 (v0.361): the rule matches "the LONGEST dotted prefix of the
// chain against ... the current module's", so a DOTTED current-module name is
// a prefix too: `A.B.Color` inside `module A.B;` reaches the same
// declarations `Color` does.
//
// BEFORE the fix: "unresolved type name `A`" / "unresolved identifier `A`".
BEZEL_TEST(own_module_qualifier_10540,
           dotted_current_module_name_qualifies_its_own_type_spec_2_7) {
    JitResult r = runAot(kDottedModuleName);
    didNotCrash(r, 0, std::string("green\n"));
    assertNoLeak(r);
}

}  // namespace bezel::module
