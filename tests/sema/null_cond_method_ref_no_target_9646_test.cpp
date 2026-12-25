// fix #9646 — the `?.` SPELLING of a method reference with NO TARGET TYPE
// bound the FIRST-DECLARED overload silently; the `.` spelling is REFUSED
// (§27.6 / §7.5 rule 2).
//
// THE SPEC.
//
// §27.6 *Method references to overloaded methods* (v0.360), verbatim:
//
//   "When the named method (or property) is overloaded, the reference is
//    resolved using the target function type at the use site. ...
//    When no target type is available (e.g., `var f := Math.Abs;` with no
//    annotation), the reference is ambiguous and the compiler reports an
//    error pointing to the candidate overloads. The user disambiguates by
//    adding a type annotation: `var f: (int) -> int := Math.Abs;`."
//
// §7.5 rule 2 (v0.359), verbatim:
//
//   "`x?.M` resolves `M` as `x.M` does."
//
// THE DEFECT (MEASURED on the base, r30-c1 @ 81d47f4cc).
//
// `x?.M` is a DISTINCT AST node (`ast::NullCondMemberExpr`), and sema's
// `resolveNullCondMember` typed a FIELD or a PROPERTY member only — so a
// METHOD member left the node with a SYMBOL but no TYPE. Two rules then
// never reached the `?.` spelling:
//
//   * §27.6's no-target rule (`reportUncalledOverloadedMethodRef`) asks the
//     node's SYMBOL, and its shape gate admitted only a bare identifier and
//     a `.` member access — so `var q := hn?.M;` over an OVERLOADED `M`
//     compiled and bound the FIRST-DECLARED overload, silently;
//   * §22.6's per-candidate formation of a method-reference ARGUMENT
//     (`narrowIntConstantToTarget`) re-types the argument, and it only
//     re-types an expression whose OWN recorded type is the one being
//     replaced — so at an OVERLOADED callee the `?.` argument was never
//     formed, the §22.6 grid could not grade its column (an untyped column
//     is undecidable), and the call was bound by the CANDIDATES' DECLARATION
//     ORDER.
//
// The `.` spelling of the same reference was refused in BOTH shapes:
// "the method reference `M` is overloaded and has no target type to select
// by (§27.6 v0.307)" and "ambiguous call to `Sink`: no overload is
// unambiguously better (§22.6)".
//
// THE FIX. The `?.` spelling now carries the type the `.` spelling carries
// — the callee's own signature read as a function type (§27.6), substituted
// at the receiver's instantiation (§14.1) — lifted to nullable, which is
// §7.5's own lift ("The result type is always nullable"). The §27.6 no-target
// rule's shape gate admits the `?.` node, so the ONE function that refuses
// the `.` spelling refuses this one too: there is no second copy of the
// rule.
//
// The rows below are the three shapes the ISSUE names, each RED on the base
// and GREEN with the fix. The must-still-admit shapes (ONE candidate, a
// target type that selects) are NOT rows here — they are green on the base,
// so they pin nothing; they are in the lane's `corpus-candidates/` directory
// with the spec sentence that decides them.
//
// per §27.6 / §7.5 rule 2 (issue #9646, v0.377)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The class under test: TWO overloads of `M`, one over an `int` and one over
// a `string`. Which one a reference binds is decided by the TARGET function
// type (§27.6) — never by the declaration order.
constexpr const char* kOverloaded =
    "module M; "
    "import System; "
    "public class Hx "
    "  public method M(i: int): int => i + 5; "
    "  public method M(s: string): int => 100; "
    "  public constructor() end constructor; "
    "end Hx; ";

// §27.6's no-target rule — the diagnostic a reference with NO target type
// gets. The message is the ONE the `.` spelling draws; the `?.` spelling
// must draw the same text (there is no second copy of the rule).
const char kNoTarget[] =
    "the method reference `M` is overloaded and has no target type to select "
    "by";

// §22.6's ambiguity — the diagnostic an overloaded callee draws when two of
// its candidates are applicable and neither is unambiguously better.
const char kAmbiguousCall[] = "ambiguous call to `Sink`";

// Every diagnostic the harness produced, concatenated.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

bool hasError(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

}  // namespace

// =====================================================================
// 1. §27.6's no-target rule, the `?.` spelling.
//
//    `var q := hn?.M;` — no annotation, so no target function type, so the
//    reference over an overloaded `M` is AMBIGUOUS and the compiler reports
//    an error pointing at the candidate overloads.
//
//    PRE-FIX (base r30-c1 @ 81d47f4cc): the program COMPILED and bound the
//    first-declared overload (`M(i: int)`) — the silent binding the issue
//    reports.
//
// per §27.6 / §7.5 rule 2 (issue #9646, v0.377)
// =====================================================================
BEZEL_TEST(sema_null_cond_method_ref_no_target_9646,
           qmark_no_target_overloaded_reference_is_ambiguous_spec_27_6) {
    std::string src =
        std::string(kOverloaded) +
        "public class Program "
        "  public static method Main(): int "
        "    using var h := new Hx(); "
        "    var hn: Hx? := h; "
        "    var q := hn?.M; "
        "    Console.WriteLine(\"unreachable\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(hasError(r, kNoTarget));
    // The refusal is a compile error at a real source location — the
    // program does not run at all.
    BEZEL_EXPECT_TRUE(
        bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// =====================================================================
// 2. §22.6's ambiguity, the `?.` spelling, at an OVERLOADED callee.
//
//    `Sink(hn?.M)` over `Sink(f: (int) -> int)` and `Sink(f: (string) ->
//    int)`: a method-reference ARGUMENT is formed per candidate against that
//    candidate's parameter type (§22.6 *Method-reference arguments*), so
//    both candidates are applicable and neither is unambiguously better —
//    the call is AMBIGUOUS and the compiler reports it.
//
//    PRE-FIX (base r30-c1 @ 81d47f4cc): the program COMPILED and called the
//    first-declared candidate (printing 6 — the int overload's body).
//
// per §22.6 / §27.6 / §7.5 rule 2 (issue #9646, v0.377)
// =====================================================================
BEZEL_TEST(sema_null_cond_method_ref_no_target_9646,
           qmark_reference_argument_at_an_overloaded_callee_is_refused_spec_22_6) {
    std::string src =
        std::string(kOverloaded) +
        "public class Program "
        "  static method Sink(f: (int) -> int): int => f(1); "
        "  static method Sink(f: (string) -> int): int => f(\"a\"); "
        "  public static method Main(): int "
        "    using var h := new Hx(); "
        "    var hn: Hx? := h; "
        "    Console.WriteLine(Sink(hn?.M)); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(hasError(r, kAmbiguousCall) ||
                      hasError(r, "no overload of `Sink` is applicable"));
    // The program must NOT run: it is a compile error either way.
    BEZEL_EXPECT_FALSE(r.ran);
}

// =====================================================================
// 3. The `??` shape — a `?.` reference with no target type, where the
//    `.` spelling of the same reference draws a §5.1 error.
//
//    `var f := hn?.M ?? G;` — the `??` operator needs the left operand's
//    type to type the join (§7.7), and an UNTYPED left operand gave the
//    join nothing: the program compiled clean.
//
//    PRE-FIX (base r30-c1 @ 81d47f4cc): the program COMPILED and drew NO
//    diagnostic at all; the `.` spelling drew "the right operand of `??` has
//    a type that is not implicitly convertible to the target type (§5.1)".
//
// per §7.7 / §5.1 / §27.6 / §7.5 rule 2 (issue #9646, v0.377)
// =====================================================================
BEZEL_TEST(sema_null_cond_method_ref_no_target_9646,
           qmark_reference_in_a_coalesce_is_typed_like_the_dot_form_spec_7_7) {
    std::string src =
        std::string(kOverloaded) +
        "public class Program "
        "  static method G(): int => -1; "
        "  public static method Main(): int "
        "    using var h := new Hx(); "
        "    var hn: Hx? := h; "
        "    var f := hn?.M ?? G; "
        "    Console.WriteLine(\"unreachable\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(hasError(r, "the right operand of `??` has a type "
                                  "that is not implicitly convertible to the "
                                  "target type"));
    BEZEL_EXPECT_FALSE(r.ran);
}
