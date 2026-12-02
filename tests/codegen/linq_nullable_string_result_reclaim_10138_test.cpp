// Codegen/runtime §28.9 + §28.3 + stdlib §5 (#10138) — a §5 `Select` / `Zip`
// callback whose RESULT TYPE is `string?` is ADMITTED (the #7170 / #7215 fix
// lifted the sema gate for the minting forms) and the runtime reclaims every
// string it minted, exactly once, however much of the sequence is consumed.
//
// THE RULING (v0.361). §28.3 *Calls mint* clause 7 and *Bare-type-parameter
// returns* callee-side clause 1 make the callee-side check VACUOUS at a
// runtime-managed substitution; stdlib §5 says "at value and runtime-managed
// substitutions no ownership attaches"; K1.6 and §28.9 put the reclamation on
// the implementation. So `xs.Select(lambda(x) => (if x.Length > 2 then x + "!" else null))`
// is a legal program, and the strings it produces must not leak.
//
// THE DEFECT (MEASURED on the base, r30-c1 @ 4bfebc142, with
// `bezelc --sanitize=address` and `ASAN_OPTIONS=detect_leaks=1`, 200 passes —
// the issue's own repros):
//
//   Select with a `string?` minting result   -> 29428 B / 1564 allocations
//   Zip   with a `string?` minting result    -> 14984 B /  800 allocations
//   Select with a `string?` BORROW result    -> 21446 B / 1164 allocations
//
// A FOURTH repro of the issue — the FUNCTION-VALUE twin (`var f: (string) ->
// string? := lambda(s) => s + "?";` then `ws.Select(f)`) — is NOT a row here:
// its 42876 B / 1800 allocations on the base are 1600 string allocations
// (25600 B + 4476 B indirect, WHICH THIS FIX REMOVES) PLUS 200 allocations
// of a 64 B closure cell that the base leaks too (a `calloc` in the callee's
// own frame) and that no part of this fix touches. That residue is a
// separate, pre-existing defect and is filed on its own; a row here must be
// RED on the base and GREEN with the fix, and this one can only be the
// latter.
//
// THE ROOT CAUSE. The #7170 fix pools a `Select` / `Zip` callback's `string`
// results (`bz_lazy_own_results` — the node records every string the callback
// writes into its element slot and releases it once at the node's dispose),
// but its `ownResultsIfString` predicate DECLINED the NULLABLE result type:
// "a `string?` result stays un-owned (the pre-fix leak)". So a `string?`
// result reached no pool at all and every string it minted leaked.
//
// THE FIX pools the nullable spelling too. A `string?` result is the SAME
// runtime-managed reference with a null state (§28.9), and the closure-call
// convention normalizes it exactly as the non-nullable one — every arm of a
// `string?` result is +1 (a borrow arm is retained; `bz_string_retain` is
// null-safe), so the produced value carries exactly one reference and the node
// owns it. A NULL element needs no special case: `bz_lazy_record_result`
// records the value the callback wrote only when it is non-null.
//
// ORACLE. `runAotChecked` — the checked AOT path with AddressSanitizer over
// the GENERATED code and LeakSanitizer at exit. Every row asserts the
// program's own output AND its exit code AND that LeakSanitizer counted
// nothing, so a silent zero-fill cannot pass. The rows LOOP (200 iterations
// inside the program), so the per-call leak cannot hide under the sanitizer's
// noise floor.
//
// per §28.3, §28.9, stdlib §5 (issue #10138)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// The issue's repro: a `Select` whose callback returns `string?` — the
// conditional's "then" arm MINTS a string (`s + "!"`) and its "else" arm is
// `null`. `ws` holds four elements; for k = 200 ("a200", "bb200", "a200",
// "ccc") all four have `Length > 2`, so all four are non-null and the counter
// is 4.
//
// The program runs `Once` 200 times (the issue's own 200-pass loop), so a
// per-call leak of one string multiplies to 200.
std::string nullableSelectProg() {
    return "module M; import System.Collections.Linq; "
           "public class P "
           "  public static method Once(k: int): int "
           "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + k.ToString(), "
           "\"a\" + k.ToString(), \"ccc\"]; "
           "    var t: int := 0; "
           "    for var w in ws.Select(lambda(s) => (if s.Length > 2 then s + \"!\" else null)) do "
           "      if w <> null then t := t + 1; end if; "
           "    end for; "
           "    return t; "
           "  end Once; "
           "  public static method Main(): int "
           "    var r: int := 0; "
           "    for var k in 1 .. 200 do r := Once(k); end for; "
           "    Console.WriteLine(r.ToString()); "
           "    return 0; "
           "  end Main; "
           "end P;";
}

// The `Zip` twin of the row above: the callback takes the two elements and
// returns `string?` ("then" mints `b + "z"`, "else" is `null`). `xs` holds
// [3, 1, 22], so `a > 2` holds for 3 and 22 — two non-null elements.
std::string nullableZipProg() {
    return "module M; import System.Collections.Linq; "
           "public class P "
           "  public static method Once(k: int): int "
           "    using var xs: Array<int> := [3, 1, 22]; "
           "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + k.ToString(), "
           "\"a\" + k.ToString(), \"ccc\"]; "
           "    var t: int := 0; "
           "    for var z in ws.Zip(xs, lambda(b, a) => (if a > 2 then b + \"z\" else null)) do "
           "      if z <> null then t := t + 1; end if; "
           "    end for; "
           "    return t; "
           "  end Once; "
           "  public static method Main(): int "
           "    var r: int := 0; "
           "    for var k in 1 .. 200 do r := Once(k); end for; "
           "    Console.WriteLine(r.ToString()); "
           "    return 0; "
           "  end Main; "
           "end P;";
}

// The BORROW twin: the callback's "then" arm is the SOURCE's own string (a
// borrow, not a mint) and its "else" arm is `null`. The pooled result is
// still a +1 reference (the closure-call convention retains a borrow arm), so
// the node owns it and gives it back at its dispose — the same accounting as
// the minting rows. The counter is 4 (all four elements are non-null for
// k = 200).
std::string nullableBorrowProg() {
    return "module M; import System.Collections.Linq; "
           "public class P "
           "  public static method Once(k: int): int "
           "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + k.ToString(), "
           "\"a\" + k.ToString(), \"ccc\"]; "
           "    var t: int := 0; "
           "    for var w in ws.Select(lambda(s) => (if s.Length > 2 then s else null)) do "
           "      if w <> null then t := t + 1; end if; "
           "    end for; "
           "    return t; "
           "  end Once; "
           "  public static method Main(): int "
           "    var r: int := 0; "
           "    for var k in 1 .. 200 do r := Once(k); end for; "
           "    Console.WriteLine(r.ToString()); "
           "    return 0; "
           "  end Main; "
           "end P;";
}

}  // namespace

// Row 1 — the ISSUE'S OWN REPRO: a `Select` whose callback's result type is
// `string?` and whose "then" arm MINTS. RED on the base (29428 B / 1564
// allocations over the 200 passes).
BEZEL_TEST(linq_nullable_string_result_reclaim_10138,
           select_nullable_string_result_reclaimed_spec_28_9) {
    expectClean(runAotChecked(nullableSelectProg()), 0, "4\n");
}

// Row 2 — the `Zip` twin of row 1. RED on the base (14984 B / 800
// allocations).
BEZEL_TEST(linq_nullable_string_result_reclaim_10138,
           zip_nullable_string_result_reclaimed_spec_28_9) {
    expectClean(runAotChecked(nullableZipProg()), 0, "2\n");
}

// Row 3 — the BORROW twin: the "then" arm is the SOURCE's own string. The
// pooled result is still a +1 reference, so the node owns it and gives it
// back at its dispose. RED on the base (21446 B / 1164 allocations).
BEZEL_TEST(linq_nullable_string_result_reclaim_10138,
           borrow_nullable_string_result_reclaimed_spec_28_9) {
    expectClean(runAotChecked(nullableBorrowProg()), 0, "4\n");
}
