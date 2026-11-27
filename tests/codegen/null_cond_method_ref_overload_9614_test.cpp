// fix #9614 — the `?.` SPELLING of a method reference to an OVERLOADED method
// bound the FIRST-DECLARED overload whatever the target function type was: a
// SILENT type confusion (§27.6 / §5.1, v0.360).
//
// THE DEFECT. §27.6: "When the named method (or property) is overloaded, the
// reference is resolved using the target function type at the use site." The
// `.` spelling (`h.M`) honours that: sema's §27.6 formation-site selector
// picks the overload whose signature unifies with the target and PUBLISHES it
// (`setMethodRefSelectedOverload`), and codegen's method-thunk emission reads
// the publication (fix #5019) instead of the first-declared member.
//
// The `?.` spelling (`hn?.M`) is a DISTINCT AST node
// (`ast::NullCondMemberExpr`) and it took NEITHER half:
//
//   * sema: `resolveNullCondMember` types a FIELD or a PROPERTY member only
//     (`sema::storageComponentType` answers for those two), so a METHOD member
//     left the node UNTYPED. `checkAssignable` therefore had no function type
//     to work with, the §27.6 selector never ran for the node, and NO
//     overload was ever published for it;
//   * codegen: the `?.` method-thunk emission (fix #9602) reads the
//     publication and falls back to the node's SYMBOL — the first-declared
//     overload — so the INT overload's thunk was called with a STRING.
//
// MEASURED on the base (r30-c1 @ d32225cc6), the issue's own probes:
//
//   * `M(i: int)` declared FIRST, target `((string) -> int)`: the program
//     printed `3905797` (garbage) instead of `100`;
//   * `M(s: string)` declared FIRST, target `((int) -> int)`: the program
//     printed `100` instead of `6`;
//   * the `.` spelling of the same two references printed `6` and `100` —
//     the correct answers — so the two spellings of ONE member disagreed.
//
// The rows below are the issue's shape, run 200× so a type confusion cannot
// hide behind one lucky call, and each row's expected output is the value the
// TARGET function type names.
//
// NO LEAK ASSERTION. The method-reference CLOSURE CELL leaks at process exit
// in this shape — a PRE-EXISTING, NONDETERMINISTIC defect (the same program
// leaks in roughly half of its runs, in BOTH spellings, on the base as well as
// on the fix), so an `assertNoLeak` row would be FLAKY rather than sharp.
// It is filed separately; these rows assert the program's OUTPUT and its exit
// code, which is what the §27.6 rule decides.
//
// per §27.6 / §5.1 (issue #9614, v0.360).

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
constexpr const char* kIntFirst =
    "module M; "
    "public class Hx "
    "  public method M(i: int): int => i + 5; "
    "  public method M(s: string): int => 100; "
    "  public constructor() end constructor; "
    "end Hx; ";

// The same class with the two overloads SWAPPED: the same two targets must
// select the same two bodies, whatever the declaration order.
constexpr const char* kStringFirst =
    "module M; "
    "public class Hx "
    "  public method M(s: string): int => 100; "
    "  public method M(i: int): int => i + 5; "
    "  public constructor() end constructor; "
    "end Hx; ";

// The program the two rows share. Per iteration:
//
//   (a) an `((int) -> int)` target over `hn?.M` — the INT overload's body
//       (`i + 5`, so 6 for the argument 1);
//   (b) an `((string) -> int)` target over `hn?.M` — the STRING overload's body
//       (100);
//   (c) the SAME reference over a NULL receiver — §7.5: "`x?.M` returns null
//       if `x` is null", so the `??` join takes its RIGHT arm (-1).
//
// The `??` right arms are the fallbacks the null receiver must select, and
// they are deliberately distinct from every overload body, so a wrong overload
// is visible in the total.
constexpr const char* kProgramTail =
    "public class Program "
    "  static method GI(i: int): int => -1; "
    "  static method GS(s: string): int => -2; "
    "  public static method Main(): int "
    "    using var h := new Hx(); "
    "    var hn: Hx? := h; "
    "    var nullRecv: Hx? := null; "
    "    var acc := 0; "
    "    for var k in 0..<200 do "
    "      var qi: ((int) -> int)? := hn?.M; "
    "      var ri := qi ?? GI; "
    "      acc += ri(1); "
    "      var qs: ((string) -> int)? := hn?.M; "
    "      var rs := qs ?? GS; "
    "      acc += rs(\"a\"); "
    "      var qn: ((int) -> int)? := nullRecv?.M; "
    "      var rn := qn ?? GI; "
    "      acc += rn(1); "
    "    end for; "
    "    Console.WriteLine(acc); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// 200 iterations of (6 + 100 - 1).
constexpr const char* kExpected = "21000\n";

// The `.` spelling needs the same fallback arms as the `?.` spelling.
constexpr const char* kDotControlFixed =
    "module M; "
    "public class Hx "
    "  public method M(i: int): int => i + 5; "
    "  public method M(s: string): int => 100; "
    "  public constructor() end constructor; "
    "end Hx; "
    "public class Program "
    "  static method GI(i: int): int => -1; "
    "  public static method Main(): int "
    "    using var h := new Hx(); "
    "    var q: ((int) -> int)? := h.M; "
    "    var r := q ?? GI; "
    "    Console.WriteLine(r(1)); "
    "    var q2: ((string) -> int)? := h.M; "
    "    var g2 := q2!; "
    "    Console.WriteLine(g2(\"a\")); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The tail of a diagnostic message, from `needle` to the end — the location
// prefix the driver prints (`<path>:<line>:<col>: `) is dropped so the two
// spellings' messages can be compared for EQUALITY.
std::string tailFrom(const std::string& text, const std::string& needle) {
    std::size_t p = text.find(needle);
    if (p == std::string::npos) return std::string();
    return text.substr(p);
}

// Every diagnostic the harness produced, concatenated.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

}  // namespace

// =====================================================================
// 1. The `?.` spelling, the INT overload declared FIRST. The int target
//    must select `M(i: int)` (6 for the argument 1) and the string target
//    must select `M(s: string)` (100) — the target function type decides,
//    not the declaration order.
//
//    PRE-FIX (base r30-c1 @ d32225cc6): the string target reached the INT
//    overload's thunk and printed garbage (3905797 in the issue's own
//    single-shot probe), so the 200-iteration total was never 21000.
//
// per §27.6 / §5.1 (issue #9614, v0.360)
// =====================================================================
BEZEL_TEST(codegen_null_cond_method_ref_overload_9614,
           null_cond_int_target_int_overload_chosen_spec_27_6) {
    std::string src = std::string(kIntFirst) + kProgramTail;
    JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, kExpected);
}

// =====================================================================
// 2. The `?.` spelling, the STRING overload declared FIRST — the same two
//    targets over the same two bodies, with the declaration order swapped.
//    The int target must still select `M(i: int)` (6), NOT the
//    first-declared `M(s: string)` (100).
//
//    PRE-FIX (base r30-c1 @ d32225cc6): the int target reached the STRING
//    overload's body and printed 100, so the total was 39800, not 21000.
//
// per §27.6 / §5.1 (issue #9614, v0.360)
// =====================================================================
BEZEL_TEST(codegen_null_cond_method_ref_overload_9614,
           null_cond_string_target_int_overload_chosen_spec_27_6) {
    std::string src = std::string(kStringFirst) + kProgramTail;
    JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, kExpected);
}

// =====================================================================
// 3. The rejection row: a target that matches NO overload. §27.6 resolves
//    the reference by the target function type, so a target no overload
//    fits leaves the reference with nothing to resolve to — and the `?.`
//    spelling must be REJECTED exactly as the `.` spelling is (the same
//    §5.1 diagnostic, from the same rule).
//
//    PRE-FIX (base r30-c1 @ d32225cc6): the `?.` spelling was ACCEPTED (the
//    node was untyped, so no §5.1 check ran at all) — a program the `.`
//    spelling rejects compiled clean under `?.`.
//
// per §27.6 / §5.1 (issue #9614, v0.360)
// =====================================================================
BEZEL_TEST(codegen_null_cond_method_ref_overload_9614,
           null_cond_no_matching_overload_rejected_like_dot_form_spec_27_6) {
    // The `.` spelling — the reference the `?.` spelling must agree with.
    JitResult dot = runAot(
        "module M; "
        "public class Hx "
        "  public method M(i: int): int => i + 5; "
        "  public method M(s: string): int => 100; "
        "  public constructor() end constructor; "
        "end Hx; "
        "public class Program "
        "  public static method Main(): int "
        "    using var h := new Hx(); "
        "    var q: ((bool) -> int)? := h.M; "
        "    Console.WriteLine(\"unreachable\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    // The `?.` spelling — the same reference, the same target.
    JitResult nullCond = runAot(
        "module M; "
        "public class Hx "
        "  public method M(i: int): int => i + 5; "
        "  public method M(s: string): int => 100; "
        "  public constructor() end constructor; "
        "end Hx; "
        "public class Program "
        "  public static method Main(): int "
        "    using var h := new Hx(); "
        "    var hn: Hx? := h; "
        "    var q: ((bool) -> int)? := hn?.M; "
        "    Console.WriteLine(\"unreachable\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");

    // The control: the `.` spelling IS rejected, at a real source location.
    BEZEL_EXPECT_FALSE(dot.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(dot));
    // The `?.` spelling is rejected too — and at the SAME rule, with the
    // SAME sentence (the location prefix aside).
    BEZEL_EXPECT_FALSE(nullCond.ran);
    BEZEL_EXPECT_TRUE(
        bezel::test::failedAtCompileTimeWithRealLocation(nullCond));
    const std::string dotMsg =
        tailFrom(diagnosticText(dot), "the initializer for");
    const std::string qMsg =
        tailFrom(diagnosticText(nullCond), "the initializer for");
    BEZEL_EXPECT_TRUE(!dotMsg.empty());
    BEZEL_EXPECT_EQ(qMsg, dotMsg);
}

// =====================================================================
// 4. The NAMED CONTROL — the `.` spelling of the same two references. It
//    is green on the base and must STAY green: §7.5 rule 2 ("`x?.M`
//    resolves `M` as `x.M` does") and the fix's own blast radius (the fix
//    must not change the `.` spelling's answer).
//
// per §27.6 / §7.5 rule 2 (issue #9614, v0.360)
// =====================================================================
BEZEL_TEST(codegen_null_cond_method_ref_overload_9614,
           dot_form_control_selects_by_target_spec_27_6) {
    JitResult r = runAot(kDotControlFixed);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6\n100\n");
}
