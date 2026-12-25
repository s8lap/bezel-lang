// fix #11310 — a METHOD REFERENCE at the end of a null-conditional chain
// (`a?.I.Up`, no call) was REFUSED with §7.4's narrowing text, while the
// CALL spelling of the same member (`a?.I.Up()`) is admitted (§7.5).
//
// THE SPEC.
//
// §7.5 *Null-conditional access* (v0.377), verbatim:
//
//   "**The chain is the whole postfix sequence** (grammar A.7's
//    `PrimaryExpr`), its plain `.`, `[ ]` and `( )` suffixes included, and a
//    suffix to the right of a `?.` is typed at the value it meets on the
//    path where it runs — the preceding segment's own declared type, never
//    the nullable type the `?.` gives the chain's result ... If any segment
//    of a chain is null, the remainder of the chain is skipped on the same
//    terms and the whole chain's result is `null`."
//
// So `a?.I.Up` is a chain whose segment is `a?.I` and whose continuation is
// `.Up`: the continuation is typed at the SEGMENT's own declared type (`In`),
// and the chain's RESULT is `null` when the segment is null. §27.6: the
// reference's formed type is "the callee's own signature read as a function
// type" — `() -> string` — and §7.5's lift makes it NULLABLE, because the
// chain's result is null for a null segment.
//
// THE DEFECT (MEASURED on the base, r30-c1 @ 81d47f4cc).
//
// `resolveNullCondChainContinuation` DECLINED the shape — "the bound-method
// formation through the chain's short-circuit is not implemented (the direct
// `x?.M` method reference is not either), so the shape is declined rather
// than admitted unsoundly" (#6070) — and the decline left §7.4's refusal in
// place:
//
//   member access `.Up` on a nullable expression result requires narrowing
//   to non-null first (§7.4)
//
// while the CALL spelling `a?.I.Up()` compiles and runs. The issue's own
// repro is the row below.
//
// THE FIX. The chain's continuation is typed by its `.` twin (the same
// discipline the chain's other continuations use), so the method-reference
// continuation carries the twin's formed type (§27.6) lifted to nullable
// (§7.5). The chain's own lowering builds the bound reference in the
// chain's NON-NULL arm and yields null in the null arm — the shape the
// chain's value continuations already take.
//
// A call through the result needs the narrowing §7.4 asks for (`f!`) or the
// null-conditional call §7.6 admits (`f?`) — a bare `f()` is refused, which
// is the row that replaces the #6070 row's own refusal.
//
// The rows below are RED on the base and GREEN with the fix. The
// must-still-admit shapes (the CALL spelling; the chain's value
// continuations) are green on the base, so they pin nothing as gtest rows:
// they are in the lane's `corpus-candidates/` directory with the spec
// sentence that decides each.
//
// per §7.5 / §27.6 / §7.6 (issue #11310, v0.377)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's program, as a string. `In` declares the method the chain's
// continuation names; `Box` holds it in an OWNED field, so the chain's
// segment reads it.
std::string issueProgram(const std::string& body) {
    return std::string(
        "module M;\n"
        "import System;\n"
        "public class In\n"
        "  public method Up(): string => \"UP\";\n"
        "end In;\n"
        "public class Box\n"
        "  public owned I: In := new In();\n"
        "end Box;\n"
        "public class Program\n"
        "  public static method Main(): int\n") +
        body +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The program RAN: it compiled, it exited 0, and it printed exactly `out`.
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The CHECKED (generated-code ASan / LSan) oracle: no diagnostic, the
// program RUNS, exits 0 — a leak or a double free is a non-zero exit — and
// prints exactly `out`. A toolchain skip is LOUD, never absorbed.
void expectRunsChecked(const std::string& source, const char* out) {
    auto r = runAotChecked(source);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(out));
}

// §7.4's narrowing refusal — the diagnostic a call through the chain's
// NULLABLE function value draws when the value is not narrowed.
bool refusedAsNarrowing(const JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find("call through a nullable function value") !=
                std::string::npos &&
            d.message.find("(\xC2\xA7""7.4)") != std::string::npos)
            return true;
    return false;
}

}  // namespace

// =====================================================================
// 1. The issue's own repro: the chain's method reference forms, and the
//    call through it (narrowed by the `if f <> null` guard) prints the
//    method's own value.
//
//    PRE-FIX (base r30-c1 @ 81d47f4cc): REFUSED — "member access `.Up` on
//    a nullable expression result requires narrowing to non-null first
//    (§7.4)".
//
// per §7.5 / §27.6 (issue #11310, v0.377)
// =====================================================================
BEZEL_TEST(sema_null_cond_chain_method_ref_11310,
           chain_method_reference_forms_and_runs_spec_7_5_27_6) {
    auto r = runAot(issueProgram(
        "    using var b := new Box();\n"
        "    var a: Box? := b;\n"
        "    var f := a?.I.Up;\n"
        "    if f <> null then Console.WriteLine(f()); end if;\n"));
    expectRan(r, 0, "UP\n");
}

// =====================================================================
// 2. The NULL arm — §7.5: "If any segment of a chain is null, the remainder
//    of the chain is skipped on the same terms and the whole chain's result
//    is `null`."  The chain's result is null over a null segment, so the
//    `??` join (§7.7) selects its right operand.
//
//    PRE-FIX: REFUSED with §7.4's text, exactly as row 1.
//
// per §7.5 / §7.7 (issue #11310, v0.377)
// =====================================================================
BEZEL_TEST(sema_null_cond_chain_method_ref_11310,
           chain_method_reference_is_null_over_a_null_segment_spec_7_5_7_7) {
    auto r = runAot(issueProgram(
        "    var a: Box? := null;\n"
        "    var f := a?.I.Up;\n"
        "    var g := f ?? lambda(): string => \"none\";\n"
        "    Console.WriteLine(g());\n"));
    expectRan(r, 0, "none\n");
}

// =====================================================================
// 3. The narrowing the value demands — §7.4: a call through a NULLABLE
//    function value needs the narrowing (or §7.6's null-conditional call),
//    so the bare `f()` is REFUSED.
//
//    This is the refusal the #6070 row
//    `bare_method_reference_continuation_keeps_the_narrowing_refusal_7_4`
//    pinned for the shape as a whole: the shape is now ADMITTED, and the
//    refusal that remains is the one the VALUE asks for.
//
//    PRE-FIX: REFUSED with §7.4's narrowing text as well — but for the
//    SHAPE ("member access `.Up` ..."), not for the call, whose text this
//    row asks for.
//
// per §7.4 / §7.6 (issue #11310, v0.377)
// =====================================================================
BEZEL_TEST(sema_null_cond_chain_method_ref_11310,
           call_through_the_nullable_chain_result_needs_narrowing_spec_7_4_7_6) {
    auto r = runAot(issueProgram(
        "    using var b := new Box();\n"
        "    var a: Box? := b;\n"
        "    var f := a?.I.Up;\n"
        "    Console.WriteLine(f());\n"));
    BEZEL_EXPECT_TRUE(refusedAsNarrowing(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// =====================================================================
// 4. The same shape, 200 iterations, on the CHECKED oracle — the bound
//    reference's capture must leave nothing behind (§28.9), and the value
//    must be the same every time.
//
//    PRE-FIX: the program is REFUSED, so it never runs.
//
// per §7.5 / §28.9 (issue #11310, v0.377)
// =====================================================================
BEZEL_TEST(sema_null_cond_chain_method_ref_11310,
           chain_method_reference_looped_is_clean_spec_7_5_28_9) {
    auto r = runAotChecked(issueProgram(
        "    using var b := new Box();\n"
        "    var a: Box? := b;\n"
        "    var acc := \"\";\n"
        "    for var k in 0..<200 do\n"
        "      var f := a?.I.Up;\n"
        "      if f <> null then acc := acc + f(); end if;\n"
        "    end for;\n"
        "    Console.WriteLine(acc.Length.ToString());\n"));
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("400\n"));
}
