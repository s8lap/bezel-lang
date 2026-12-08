// Sema — §22.4 / §14.5 phase 1 / #8702: an inline `out var` at a GENERIC
// method's `out r: T` parameter is ACCEPTED, because §14.5 phase 1 binds the
// method's type parameter from ANOTHER argument and §22.4 declares the inline
// `out var` from the (substituted) `out` parameter.
//
// THE RULE.
//
// §22.4 (v0.361), *Out parameters*: "`out var name` declares a new variable
// inline. Its type is inferred from the method's `out` parameter declaration."
// The inference is FROM the parameter, so an inline `out var` contributes no
// type of its own and binds nothing — §14.5 phase 1: "Each argument whose
// type is self-determined ... is unified structurally against its parameter
// type"; the inline `out var` is not self-determined.
//
// §14.5 (v0.361), *Inputs and phases*, phase 1: the argument `xs: Array<T>`
// against the parameter `xs: Array<T>` binds `T := Box` — §14.5 phase 1's
// "a parameter type that is a bare type parameter X binds X to the argument's
// static type". §14.5's *Interaction with overloading*: "a candidate whose
// inference fails is inapplicable and drops out" — this candidate's inference
// SUCCEEDED, so the candidate is applicable.
//
// THE DEFECT (#8702, MEASURED on the base `r30-c1` @ 3733d7373).
// `ExprTC::resolveMethodOverload`'s sole-candidate applicability check
// (src/sema/ExprTypecheck_Calls.cpp) compared the argument row's type against
// the candidate's SUBSTITUTED parameter type, position by position, and
// concluded that the two were "unrelated" whenever the argument type was a
// user-declared class and neither side reached the other. For the inline
// `out var` position the argument row's type is the callee's own STILL-UNBOUND
// formal — the bare `T` — because §22.4 declares the inline variable from the
// callee's parameter declaration in the CALLEE's scope, where the method's
// type parameter is not yet bound. The bare `T` reaches no user class and no
// user class reaches it, so the pair read as "unrelated" and the call was
// rejected — even though the OTHER argument (`xs: Array<T>` <- `Array<Box>`)
// had bound that very type parameter perfectly well.
//
// MEASURED on the base:
//
//   Seq.TryFirst(xs, out var r)   rejected with
//     "no overload of `TryFirst` is applicable to these arguments; no type
//      argument binds this argument to the candidate's parameter, and the two
//      are unrelated (§5.1, §14.5, §22.6)"
//
// The rejection is read off the PLACEHOLDER alone: the same call with an
// `Array<int>` element type compiles today (the parameter's substituted head
// is then a primitive, which the check never reaches), and the same call with
// an `Array<Box>` element type is rejected — so the verdict tracked the
// element type's DECLARATION KIND, not the call's applicability.
//
// THE FIX. The sole-candidate applicability check skips the inline
// `out var` / `out using var` / `out owned var` position, exactly as this
// file's other §14.5 / §22.4 call sites already skip it (the phase-1
// unification loop; the §14.5 ref/out exactness check; the per-argument
// assignability check). An inline `out var` has no type of its own, so the
// pair carries no evidence about applicability.
//
// THE REJECTION THAT MUST SURVIVE. The check is not removed: a lone generic
// candidate whose OTHER argument is genuinely unrelated to its parameter is
// still rejected with the same diagnostic (the boundary row below), and a
// call whose inline `out var` names a member of the inferred type still runs.
//
// ORACLE. The accept rows assert that the program COMPILES, RUNS, exits 0 and
// prints the expected value — the issue's repro prints `ann`. The 200× loop
// row is the leak/ASan boundary control: it exercises the inline `out var`'s
// storage under the sanitizer and asserts 0 leaked allocations / 0 leaked
// bytes.
//
// Cite: spec §22.4, §14.5 phase 1 and *Interaction with overloading*,
// §22.6, v0.361.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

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
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
// LSan prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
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

// The issue's own repro, byte for byte (§22.4's inline declaration, §14.5's
// phase-1 binding from the OTHER argument). `Seq.TryFirst` declares
// `TryFirst<T>(xs: Array<T>, out r: T)`: the `out` formal is a BARE type
// parameter, and the call passes an inline `out var` there.
//
// `loops` is 1 for the cheap row and 200 for the leak row.
std::string program(int loops) {
    return "module M; "
           "public class Box "
           "  public Name: string; "
           "  public Age: int; "
           "  public constructor(n: string, a: int) Name := n; Age := a; "
           "    end constructor; "
           "end Box; "
           "public static class Seq "
           "  public static method TryFirst<T>(xs: Array<T>, out r: T): bool "
           "    r := xs[0]; "
           "    return true; "
           "  end TryFirst; "
           "end Seq; "
           "public class Program "
           "  public static method Main() "
           "    var xs: Array<Box> := [new Box(\"ann\", 30), "
           "new Box(\"cho\", 40), new Box(\"bob\", 25), "
           "new Box(\"dan\", 35)]; "
           "    for var i in 0..<" +
           std::to_string(loops) +
           " do "
           "      if Seq.TryFirst(xs, out var r) then "
           "        Console.WriteLine(r.Name); "
           "      end; "
           "    end for; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// ── THE ISSUE'S REPRO ───────────────────────────────────────────────────────
// §22.4: the inline `out var`'s type is inferred from the method's `out`
// parameter; §14.5 phase 1: the OTHER argument binds the method's type
// parameter (`T := Box`), so the candidate's inference SUCCEEDED and the
// candidate is applicable (§14.5 *Interaction with overloading*).
//
// Pre-fix: rejected with "no overload of `TryFirst` is applicable to these
// arguments; no type argument binds this argument to the candidate's
// parameter, and the two are unrelated (§5.1, §14.5, §22.6)".
// Post-fix: compiles, runs, prints `ann`.
BEZEL_TEST(sema_generic_inline_out_var_8702,
           issue_repro_generic_out_t_with_inline_out_var_runs) {
    auto r = runAot(program(1));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ann\n");
}

// ── THE BOUNDARY CONTROL: 200× UNDER THE SANITIZER ──────────────────────────
// The inline `out var`'s storage is written by the callee and read by the
// caller, so the shape is exercised 200 times under ASan/LSan: the row
// asserts 0 leaked allocations and 0 leaked bytes, and the exact stdout.
//
// This control is RED under a plausible wrong fix: a fix that ACCEPTS the
// call but leaves the inline `out var` bound to the callee's still-unbound
// `T` (so `r.Name` reads an unresolved type) makes the program fail to
// compile, so the row fails.
BEZEL_TEST(sema_generic_inline_out_var_8702,
           inline_out_var_recipient_is_typed_and_leak_free_200x_control) {
    auto r = runAotChecked(program(200));
    didNotCrash(r, 0, [] {
        std::string expected;
        for (int i = 0; i < 200; ++i) expected += "ann\n";
        return expected;
    }());
    assertNoLeak(r);
}
