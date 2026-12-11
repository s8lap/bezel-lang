// Sema — #8682 fix-forward / §14.5 phase 2 + phase 3, §5.1, §22.6 step 3
// "Applicability over the (substituted) signatures" (v0.361).
//
// THE DEFECT. §14.5 (v0.361), *Interaction with overloading*: "Inference is
// per candidate and precedes applicability: each generic candidate infers
// against the call independently; a candidate whose inference fails is
// inapplicable and drops out (the call then resolves among the remaining
// candidates as usual)." Inference PRECEDES applicability — it does not
// REPLACE it. A candidate whose inference SUCCEEDS is still judged for
// applicability, argument by argument, against its SUBSTITUTED signature
// (§22.6 step 3), and §5.1 admits "`null` converts only to a nullable type".
//
//     public static method F<T, K>(xs: Array<T>, key: (T) -> K, d: K): int
//     public static method F<T>(xs: Array<T>, key: (T) -> string?, d: string?): int
//     ...
//     Console.WriteLine(Q.F(xs, lambda(v) => null, "x"));
//
// Here the `d` argument binds `K := string`, so the `F<T, K>` candidate's
// inference SUCCEEDS — and the bare-`null` lambda body is then judged at the
// SUBSTITUTED slot `(T) -> string`, whose return is NOT nullable: the
// candidate is INAPPLICABLE and drops out. The `F<T>` candidate — whose slot
// is `string?` — applies, and the call prints `2`.
//
// MEASURED on the branch tip this lane started from (the #8682 commit as
// reviewed): the call printed `1` — the `F<T, K>` candidate was selected and
// a `null` was let into a non-nullable `string` local. The same program with
// the generic overload declared SECOND, and with `int?` slots, printed `1`
// too. And the shape that READS the result back (`var r := Q.F(...);
// r.Length`) compiled and then SEGVed under ASan: a non-nullable `string`
// local holding `null`.
//
// THE FIX is in `resolveMethodOverload` (src/sema/ExprTypecheck_Calls.cpp):
// the drop-out block now drops a candidate the §5.1 judgement ruled out, not
// only one whose inference failed — and it still drops nothing when every
// candidate is ruled out, so the §14.5 phase-3 "cannot infer" error of the
// `s14_5_6407` shape stands.
//
// FIX-FORWARD 2 (the review's blocking finding). §22.6 (v0.361),
// *Implicit conversions and tie-breaking*, "Generic candidates": "A member of
// a generic type is not a generic candidate by its type's parameters ... the
// call is judged at the receiver's instantiation." The §5.1 judgement was made
// on the DECLARED return slot, so a slot naming the ENCLOSING CLASS's own
// type parameter (`Holder<S>`'s `F`, whose slot is `(Box) -> S`) was read as
// a non-nullable `S` and the candidate was ruled out — at a receiver whose
// instantiation (`Holder<string?>`) makes the slot `(Box) -> string?`, which a
// bare `null` DOES reach. A VALID program was REJECTED.
//
// The judgement is now made at the receiver's instantiation (the same
// substitution the applicability ranking applies to the candidate's own
// formal), and a slot that still names a type parameter of the enclosing
// type — the receiver's instantiation did not supply it — is not judged at
// all.
//
// MEASURED on the tip this lane started from: `h04` and `h05` were REJECTED
// ("the argument `xs` to call to `F` has a type that is not implicitly
// convertible to the target type (§5.1)") and `h01` printed `2` — the
// applicable class-slot candidate silently dropped, a pick flip. All three
// print `1` now.
//
// THE VALUES. The accepted rows assert the program's EXACT stdout, so a
// candidate that was admitted but not lowered (a degraded slot) fails the
// row, and the rows run the call 200 times so the sanitizer leg has a leak
// signal.
//
// ORACLE. `runAot`. Each row asserts EXACT stdout, the exit code, and no
// leak.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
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
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The `Box` class the repro's argument needs.
const char* kBox =
    "public class Box "
    "  public Name: string; "
    "  public Age: int; "
    "  public constructor(n: string, a: int) Name := n; Age := a; end constructor; "
    "end Box; ";

// The TWO-CANDIDATE overload set of the review's probe `a12`: the generic
// candidate whose `K` another argument binds FIRST, the applicable one
// SECOND. The `d` argument is what binds `K`, so the generic candidate's
// inference SUCCEEDS — which is exactly the shape the pre-fix code judged
// by its inference alone and never by its applicability.
const char* kOverloadsGenericFirst =
    "public static class Q "
    "  public static method F<T, K>(xs: Array<T>, key: (T) -> K, d: K): int "
    "    return 1; "
    "  end F; "
    "  public static method F<T>(xs: Array<T>, key: (T) -> string?, d: string?): int "
    "    return 2; "
    "  end F; "
    "end Q; ";

// The SAME set with the declarations SWAPPED: the pick must not depend on
// the order the two candidates are declared in. (This shape is one of the two
// rows moved to the corpus candidates — the program is kept there as
// `8682_BASEGREEN_b06_generic_candidate_declared_second.bzl`.)

// The `int?` twin of the same shape: §5.1's nullability rule does not name
// `string` specifically, so the same pick must hold for an `int` slot. (This
// shape is the other of the two rows moved to the corpus candidates — the
// program is kept there as `8682_BASEGREEN_b07_int_slots.bzl`.)

// The CLASS type parameter in the return slot — the review's probes
// `h04` / `h05` / `h01`. `Holder<S>`'s `F` returns through the ENCLOSING
// type's own type parameter, so §22.6 (v0.361), *Implicit conversions and
// tie-breaking*, "Generic candidates" — "a member of a generic type is not a
// generic candidate by its type's parameters ... the call is judged at the
// receiver's instantiation" — judges the slot at `Holder<string?>`, where
// `S` is `string?` and the slot `(Box) -> string?` DOES admit a bare `null`
// body (§5.1: "`null` converts only to a nullable type").
//
// The first overload's `xs` is `Array<Box>` (the argument's own type), so it
// applies; the second's is `Array<string>`, which does not apply to an
// `Array<Box>` argument (§12.9: `Array` is invariant in its element).
const char* kHolderClassSlot =
    "public class Holder<S> "
    "  public method F(xs: Array<Box>, key: (Box) -> S): int return 1; end F; "
    "  public method F(xs: Array<string>, key: (Box) -> Box?): int return 2; end F; "
    "  public constructor() end constructor; "
    "end Holder; ";

// The SAME overload set with the declarations SWAPPED: the pick must not
// depend on the order the two candidates are declared in.
const char* kHolderClassSlotSwapped =
    "public class Holder<S> "
    "  public method F(xs: Array<string>, key: (Box) -> Box?): int return 2; end F; "
    "  public method F(xs: Array<Box>, key: (Box) -> S): int return 1; end F; "
    "  public constructor() end constructor; "
    "end Holder; ";

// The same shape with BOTH overloads applicable (`h01`): the class-slot
// candidate is declared first and is picked.
const char* kHolderClassSlotBoth =
    "public class Holder<S> "
    "  public method F(xs: Array<Box>, key: (Box) -> S): int return 1; end F; "
    "  public method F(xs: Array<Box>, key: (Box) -> Box?): int return 2; end F; "
    "  public constructor() end constructor; "
    "end Holder; ";

// The program: the overload set plus a `Main` that calls it `loops` times
// and prints the LAST result. `loops` of 1 keeps the cheap rows cheap; the
// leak rows use 200.
std::string program(const std::string& overloads, const std::string& dArg,
                    int loops) {
    return std::string("module M8682FF; ") + kBox + overloads +
           "public class Program "
           "  public static method Main() "
           "    var xs: Array<Box> := [new Box(\"ann\", 30), new Box(\"dan\", 35)]; "
           "    var last: int := 0; "
           "    for var i in 0..<" + std::to_string(loops) + " do "
           "      last := Q.F(xs, lambda(v) => null, " + dArg + "); "
           "    end for; "
           "    Console.WriteLine(last); "
           "  end Main; "
           "end Program;";
}

// The program for the class-type-parameter slot: the overload set plus a
// `Main` that calls it on a `Holder<string?>` `loops` times and prints the
// LAST result.
std::string holderProgram(const std::string& holder, int loops) {
    return std::string("module M8682FF; ") + kBox + holder +
           "public class Program "
           "  public static method Main() "
           "    var xs: Array<Box> := [new Box(\"ann\", 30), new Box(\"dan\", 35)]; "
           "    var h := new Holder<string?>(); "
           "    var last: int := 0; "
           "    for var i in 0..<" + std::to_string(loops) + " do "
           "      last := h.F(xs, lambda(v) => null); "
           "    end for; "
           "    Console.WriteLine(last); "
           "  end Main; "
           "end Program;";
}

}  // namespace

// ── THE REVIEW'S PROBE `a12` ────────────────────────────────────────────────
// §14.5 phase 2 + §5.1 + §22.6 step 3: the generic candidate's inference
// succeeds (`d` binds `K := string`) and it is STILL inapplicable — the
// bare-`null` lambda body does not reach the non-nullable substituted slot
// `(T) -> string` — so it drops out and the `F<T>` candidate wins.
//
// MEASURED on the branch tip this lane started from: printed `1`.
BEZEL_TEST(overload_candidate_judged_after_inference_8682,
           other_argument_binds_k_candidate_is_still_judged_spec_5_1_22_6) {
    JitResult r = runAot(program(kOverloadsGenericFirst, "\"x\"", 200));
    didNotCrash(r, 0, "2\n");
    assertNoLeak(r);
}

// ── THE REVIEW'S PROBES `h04` / `h05` / `h01` ─────────────────────────────────
// §22.6 (v0.361), *Implicit conversions and tie-breaking*, "Generic
// candidates": "A member of a generic type is not a generic candidate by its
// type's parameters ... the call is judged at the receiver's
// instantiation." `Holder<S>`'s `F` returns through the ENCLOSING class's own
// type parameter, so its return slot is judged at the receiver's
// instantiation — `Holder<string?>`, where `S` is `string?` and the slot is
// `(Box) -> string?`, which §5.1's "`null` converts only to a nullable type"
// admits.
//
// MEASURED on the tip this lane started from: the call was REJECTED — "the
// argument `xs` to call to `F` has a type that is not implicitly convertible
// to the target type (§5.1)" — the APPLICABLE candidate having been ruled
// out on the UNSUBSTITUTED slot (the class's `S` read as a non-nullable
// `S`), so only the INAPPLICABLE one was left. The program is legal.
BEZEL_TEST(overload_candidate_judged_after_inference_8682,
           class_type_param_slot_is_judged_at_the_receiver_instantiation_spec_22_6) {
    JitResult r = runAot(holderProgram(kHolderClassSlot, 200));
    didNotCrash(r, 0, "1\n");
    assertNoLeak(r);
}

// The same shape with the two overloads declared in the other order: the
// pick must not depend on the declaration order.
//
// MEASURED on the tip this lane started from: the same §5.1 rejection.
BEZEL_TEST(overload_candidate_judged_after_inference_8682,
           class_type_param_slot_declared_second_spec_22_6) {
    JitResult r = runAot(holderProgram(kHolderClassSlotSwapped, 200));
    didNotCrash(r, 0, "1\n");
    assertNoLeak(r);
}

// The shape where BOTH overloads apply (`h01`): the class-slot candidate is
// declared first and is picked — its substituted signature at
// `Holder<string?>` is `(Array<Box>, (Box) -> string?) -> int`, which differs
// from the other candidate's, so §22.6's ordinary resolution picks it.
//
// MEASURED on the tip this lane started from: printed `2` — the applicable
// class-slot candidate had been silently dropped and the other picked.
BEZEL_TEST(overload_candidate_judged_after_inference_8682,
           class_type_param_slot_wins_over_the_nullable_slot_spec_22_6) {
    JitResult r = runAot(holderProgram(kHolderClassSlotBoth, 200));
    didNotCrash(r, 0, "1\n");
    assertNoLeak(r);
}

// ── THE REVIEW'S PROBE `c02` (the SEGV) ─────────────────────────────────────
// The same shape, but the call's RESULT is read back. The applicable
// candidate's return type is `string?`, so `r.Length` needs a §7.4
// narrowing — the call is REJECTED, and no `null` ever reaches a
// non-nullable `string` local.
//
// MEASURED on the branch tip this lane started from: COMPILED and then SEGVed
// under ASan (a null read in `Main`) — the unsound pick was the compiler's.
BEZEL_TEST(overload_candidate_judged_after_inference_8682,
           unsound_pick_is_rejected_before_it_can_be_read_spec_7_4) {
    JitResult r = runAot(
        "module M8682FF; "
        "public class Box "
        "  public Name: string; "
        "  public constructor(n: string) Name := n; end constructor; "
        "end Box; "
        "public static class Q "
        "  public static method F<T, K>(xs: Array<T>, key: (T) -> K, d: K): K "
        "    return key(xs[0]); "
        "  end F; "
        "  public static method F<T>(xs: Array<T>, key: (T) -> string?, "
        "d: string?): string? "
        "    return d; "
        "  end F; "
        "end Q; "
        "public class Program "
        "  public static method Main() "
        "    var xs: Array<Box> := [new Box(\"ann\")]; "
        "    var r := Q.F(xs, lambda(v) => null, \"x\"); "
        "    var n: int := r.Length; "
        "    Console.WriteLine(n); "
        "  end Main; "
        "end Program; ");
    // The program is REJECTED — it never runs, so no `null` is ever read.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "member access `.Length` on a nullable value requires narrowing it "
           "to non-null first (§7.4)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}
