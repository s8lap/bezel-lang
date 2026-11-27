// Codegen — fix #9533 (§27.5 *Closures* / §28.9 *Runtime-managed types* /
// §28.11 *Collection element ownership*, v0.360): the closure environment
// destructor discharged the CALLER's rebuilt-Key reference for a captured
// `DictionaryEntry<string,V>` PARAMETER — a heap-use-after-free.
//
// THE DEFECT. §28.11's indexer-get row: the copy-out of a
// `DictionaryEntry<string,V>`'s `Key` is "a runtime-managed reference the copy
// holds", and §28.9 makes `string` runtime-managed, so the CALLER's local holds
// ONE +1 on the rebuilt Key the terminal minted. §28.1 makes `owned` a compile
// error on such a parameter (it is an ordinary record, and its Key is a
// `string`), so the callee's parameter is an unmodified BORROW: the callee's
// copy of the entry ALIASES the caller's +1.
//
// #2689's captured-PARAMETER rule — the one the `string` twin follows
// (#2689 / #9069) — is "N captures => N retains => N envdtor releases, leaving
// the caller's +1 untouched". The `DictionaryEntry` PARAMETER did NEITHER
// half:
//
//   * the capture took NO reference (the generated module contains ZERO
//     `bz_string_retain` calls), and
//   * the envdtor DID discharge the Key: #4127's arm
//     (`ce.freeCellInEnvdtor && isDictEntryStringKeyTypeRef(ce.semaTy)`,
//     `src/codegen/LlvmBackend_Exprs2.cpp`) is not restricted to captures of
//     LOCALS, and it fired for a PARAMETER capture too.
//
// So the envdtor released a reference it never retained — the CALLER's. The
// caller's frame outlives the closure, so the caller read freed memory.
//
// MEASURED on the base (`r30-c1` @ 577ecfcba), the issue's literal repro
// under `scripts/agent_check.sh --probe --asan`:
//
//   ERROR: AddressSanitizer: heap-use-after-free on address 0x7b5676be0048
//   READ of size 8 at 0x7b5676be0048 thread T0
//       #0 ... in main
//   freed by thread T0 here:
//       #0 ... in free
//       #1 ... in bz$lam$0$envdtor bezel
//   previously allocated by thread T0 here:
//       #0 ... in calloc
//       #1 ... in main
//
// THE LOCAL TWIN IS SOUND, and says why. #4127's discharge is a TRANSFER
// there: the local's own scope-end `dictEntryKeyRelease` was never registered
// (the escape walk treats ANY capture as an escape), so the closure took over
// the local's +1, and #694's "definitely escaping" proof means the local is
// dead by the time the envdtor runs. A PARAMETER has no such proof: the
// CALLER's frame outlives the closure.
//
// THE FIX. The capture takes a reference of its OWN on the rebuilt Key its
// cell holds — #2689's rule for this shape — so the envdtor discharges
// exactly that reference and the caller's +1 is untouched.
//
// fix-forward #9533: the retain and the discharge are now gated on ONE
// predicate — a PARAMETER capture of a string-keyed `DictionaryEntry`
// (`ce.sym != nullptr` plus the type), NOT on `ce.freeCellInEnvdtor` (this
// envdtor is the CELL's free site). That flag is false for a parameter
// captured by MORE THAN ONE lambda, by a lambda inside a LOOP, and by a
// not-definitely-escaping lambda — and in exactly those shapes the capture
// held a RAW copy of the caller's Key while the caller's own discharge freed
// it (a heap-use-after-free; the review's b1/b2/b3 probes). The `string`
// parameter twin (#2689 / #9069) already worked that way — "N captures ⇒ N
// retains ⇒ N envdtor releases, leaving the caller's +1 untouched" — and
// this shape now follows it.
//
// THE RESIDUAL — NOW CLOSED FOR THIS SHAPE, BY THE FIX-FORWARD. The caller's
// own +1 — the rebuilt Key's reference, which the caller owns (§28.11's
// indexer-get row) — was never discharged: the escape walk declined the
// caller's scope-end Key release because the argument is "passed elsewhere"
// (#9400's filed defect, which needs no capture at all). That leak is
// PRE-EXISTING and the BASE masked it by OVER-RELEASING the caller's
// reference in the envdtor, so it was invisible until the capture took a
// reference of its own. The fix-forward #9533 closes it for a callee whose
// body the compiler can see: the callee-body walk proves the parameter does
// not outlive the call (a capture is not an escape — the capture holds a
// reference of its own — and a `.Key` / `.Value` read is a read), so the
// caller's scope-end release is armed and the caller's +1 is discharged.
// MEASURED: this row's program, 200 calls, 0 bytes / 0 allocations leaked
// after the fix-forward; 7000 bytes / 400 allocations before it.
//
// The residual that REMAINS is the callee whose body the compiler cannot see
// (an IMPORTED library's method, an INTERFACE-dispatched call): there the
// callee may keep the entry past the call, so the caller's +1 must stay —
// the leak direction, never a crash. That shape has its own rows in
// tests/codegen/dict_entry_param_capture_multi_9533_test.cpp.
//
// ORACLE. `runAotChecked` — the AOT path with the AddressSanitizer pass over
// the GENERATED module AND LeakSanitizer at exit. The leak detection has to
// be ON: the row now pins that the caller's own +1 is discharged (the
// fix-forward's caller-side half), and the AddressSanitizer leg — the one
// that sees the use-after-free — pins that the capture holds a reference of
// its own. A fix that left the envdtor discharging the caller's reference
// would die here with a heap-use-after-free.
//
// The two boundary controls run on the CHECKED oracle (`runAotChecked`,
// LeakSanitizer included) and must stay CLEAN: the captured LOCAL twin and
// the `string` PARAMETER twin. A fix that took the retain twice, or widened
// the envdtor's discharge to the local path, would over-release there (the
// runtime's §28.9 over-release check aborts, and ASan's double-free detector
// fires).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// THE ISSUE'S LITERAL REPRO, verbatim, with the caller's loop around it so
// the shape is exercised 200 times (one call per iteration). The closure
// `g` dies at the end of the `do` block and the caller then reads the Key —
// the read that used to hit freed memory.
//
// "xy".Length (2) + 9 = 11 per call, 200 calls -> 2200; the last read of the
// Key is "xy".Length = 2.
std::string issueRepro() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Make(fe: DictionaryEntry<string, int>): () -> int "
        "    return lambda() => fe.Key.Length + fe.Value; "
        "  end Make; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    var last := 0; "
        "    for var j in 0 ..< 200 do "
        "      var d := new Dictionary<string, int>(); "
        "      d.Add(\"xy\", 9); "
        "      var fe := d.First(); "
        "      var r := 0; "
        "      do "
        "        var g := Make(fe); "
        "        r := g(); "
        "      end do; "
        "      total := total + r; "
        "      last := fe.Key.Length; "
        "    end for; "
        "    Console.WriteLine($\"{total} {last}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// The captured LOCAL twin — #4127's shape, where the envdtor's discharge is a
// TRANSFER of the local's own +1 (the escape walk declines the local's
// scope-end Key release, and #694's proof says the local is dead by the time
// the envdtor runs). It must stay CLEAN: the fix must not make the local case
// retain twice (the envdtor would then release a reference twice) nor make it
// leak (a retain with no matching release).
//
// "xy".Length (2) + 9 = 11 per call, 200 calls -> 2200; the last read is 2.
std::string capturedLocalTwin() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var total := 0; "
        "    var last := 0; "
        "    for var j in 0 ..< 200 do "
        "      var d := new Dictionary<string, int>(); "
        "      d.Add(\"xy\", 9); "
        "      var fe := d.First(); "
        "      var r := 0; "
        "      do "
        "        var g := lambda() => fe.Key.Length + fe.Value; "
        "        r := g(); "
        "      end do; "
        "      total := total + r; "
        "      last := fe.Key.Length; "
        "    end for; "
        "    Console.WriteLine($\"{total} {last}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// The `string` PARAMETER twin — #2689 / #9069's shape, whose capture already
// takes a reference of its own and whose envdtor already releases exactly
// that. It must stay CLEAN: the fix must not widen the capture's retain to
// the `string` path (a second retain with no second release would leak; a
// widened envdtor discharge would over-release the caller's argument).
//
// $"{9}".Length = 1 per call, 200 calls -> 200.
std::string stringParamTwin() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Make(s: string): () -> int "
        "    return lambda() => s.Length; "
        "  end Make; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var j in 0 ..< 200 do "
        "      var s := $\"{9}\"; "
        "      var g := Make(s); "
        "      total := total + g(); "
        "    end for; "
        "    Console.WriteLine($\"{total}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

}  // namespace

// ---------------------------------------------------------------------------
// THE BUG ROW — the captured `DictionaryEntry<string,V>` PARAMETER.
// ---------------------------------------------------------------------------
//
// RED on the base (r30-c1 @ 577ecfcba): the envdtor discharges the CALLER's
// rebuilt Key and the caller's read of it is a heap-use-after-free
// ("freed by thread T0 here: ... in bz$lam$0$envdtor ... READ of size 8 ...
// in main"), so the program aborts under the AddressSanitizer leg and the row
// fails on `r.ran` and on the sanitizer text.
// RED on the first #9533 commit (16baea7d9) as well, for the OTHER reason:
// the capture now holds a reference of its own, so the envdtor no longer
// over-releases the caller's, and the caller's own +1 — never discharged —
// leaks 7000 byte(s) in 400 allocation(s) over the 200 calls.
// GREEN with the fix-forward: the capture holds a reference of its own, the
// envdtor discharges exactly that, the caller's own +1 is discharged at the
// caller's scope end, and the caller's read is of live memory.
BEZEL_TEST(dict_entry_param_capture_envdtor_uaf_9533,
           escaping_captured_dictentry_param_leaves_the_callers_key_alive) {
    JitResult r = runAotChecked(issueRepro());
    expectClean(r, 0, "2200 2\n");
}

// ---------------------------------------------------------------------------
// THE BOUNDARY CONTROLS — the shapes that must NOT change.
// ---------------------------------------------------------------------------

// The captured LOCAL twin stays CLEAN (no leak, no crash): #4127's discharge
// is a transfer of the local's own +1 there, and this fix must not touch it.
BEZEL_TEST(dict_entry_param_capture_envdtor_uaf_9533,
           captured_dictentry_local_twin_stays_clean) {
    JitResult r = runAotChecked(capturedLocalTwin());
    expectClean(r, 0, "2200 2\n");
}

// The `string` PARAMETER twin stays CLEAN: #2689 / #9069's capture already
// takes a reference of its own, and this fix must not take a second one.
BEZEL_TEST(dict_entry_param_capture_envdtor_uaf_9533,
           string_param_capture_twin_stays_clean) {
    JitResult r = runAotChecked(stringParamTwin());
    expectClean(r, 0, "200\n");
}
