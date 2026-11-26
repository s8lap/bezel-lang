// Codegen — fix #9372 (§28.9 *Runtime-managed types* / §28.11 *Collection
// element ownership* / §27.5 *Closures*, v0.359): a string-keyed
// `DictionaryEntry<string,V>` local that is REASSIGNED after its Key was
// CAPTURED leaked the rebuilt Key the reassignment displaced.
//
// THE DEFECT. §28.11's element slot policy gives the copy-out of a
// `DictionaryEntry<string,V>`'s Key the runtime-managed-reference treatment:
// "copy out (a runtime-managed reference the copy holds — a
// `DictionaryEntry<string, V>`'s `Key` — keeps §28.9's unbounded lifetime
// through every later mutation or disposal of the collection)". §28.9 makes
// `string` runtime-managed, so the local holds ONE +1 on the rebuilt Key (a
// fresh `bz.string` header plus a fresh payload, `bz_string_born`, refcount 1)
// and the compiler must discharge that +1 exactly once.
//
// A CAPTURED local's own scope-end Key release is DECLINED — #3720's
// documented trade-off: "`StringEscapeWalker` treats ANY closure capture as
// an escape for that predicate's purposes, independent of whether the CAPTURING
// closure itself escapes, so registration is declined regardless." The capture
// CELL's own free is the discharge point instead: #4165 put a
// `dictEntryKeyReleaseDeferred` flag on that free, and the free emits the GEP
// of the cell's field 0 plus `bz_string_release` before freeing the cell
// (#9252 completed the owner-scope arm of that machinery).
//
// But a REASSIGNMENT overwrites the Key in TWO places — the local's own slot
// AND the capture cell's by-value copy of the entry (§27.5's shared storage):
// the IR stores the new entry into the cell AND into the local's slot. So the
// DISPLACED Key loses its only owner — the cell's copy now holds the NEW Key
// and the local's slot holds the NEW Key — and nothing releases it.
//
// MEASURED on the base (r30-c1 @ bc729a887), the issue's own repro, verbatim,
// under ASan/LSan (`agent_check.sh --probe --asan`):
//
//   2800
//   Direct leak of 6400 byte(s) in 200 object(s) allocated from:  #0 calloc
//   Indirect leak of 600 byte(s) in 200 object(s) allocated from: #0 calloc
//   SUMMARY: AddressSanitizer: 7000 byte(s) leaked in 400 allocation(s).
//
// 32 B (the `bz.string` header) + 3 B (the "xy" payload) per iteration — the
// DISPLACED `d.First()` Key. The program's own value is CORRECT (2800 =
// 200 × (2 + 9 + 3)) — a pure leak, never a use-after-free or a double-free.
//
// THE FIX. Release the DISPLACED Key at the reassignment (the escape walk's
// proof that the local holds the SOLE +1 on the Key it displaces is the gate;
// see the commit body). The capture cell's free still discharges the Key the
// slot holds afterwards, so each Key is released exactly once.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. The rows assert
// the program's own output and exit value as well as the leak count, so a
// silent zero-fill cannot pass, and they LOOP (200 iterations inside the
// program, the issue's own repro), so the 35 B/iteration leak cannot hide
// under the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. The two leak rows are RED on the base (r30-c1 @
// bc729a887): "SUMMARY: AddressSanitizer: 7000 byte(s) leaked in 400
// allocation(s)" (identical bytes — the displaced Key is the same whichever
// order the capture and the reassignment take). The third row is the
// OVER-RELEASE GUARD: it pins that a reassignment whose RIGHT-HAND SIDE is
// NOT a +1 producer (a SELF-assignment, `fe := fe;`, on a captured local)
// does NOT release anything — the displaced Key and the slot's Key are the
// SAME pointer there, so releasing it would take it to refcount 0 and the
// capture cell's own free would release it a second time. That row is GREEN
// on the base (the cell's free discharges the Key exactly once) and must stay
// GREEN: an over-release aborts the program with the runtime's §28.9
// over-release check, which the row's exit-code assertion catches, and
// AddressSanitizer reports it as a heap-use-after-free.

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

// The issue's own repro, VERBATIM: a string-keyed DictionaryEntry local bound
// to `d.First()`, captured by a non-escaping closure BEHIND AN `if` INSIDE A
// LOOP, and then REASSIGNED (`fe := d.Last();`) — the reassignment displaces
// the rebuilt Key in both the local's slot and the capture cell.
//
// The program's own value: per iteration the closure yields "xy".Length (2) +
// the value (9) = 11, and the reassigned entry's Key length is 3 ("abc") —
// 200 × (11 + 3) = 2800.
std::string issueRepro() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var d := new Dictionary<string, int>(); "
        "      d.Add(\"xy\", 9); "
        "      d.Add(\"abc\", 4); "
        "      var fe := d.First(); "
        "      if i >= 0 then "
        "        var g := lambda() => fe.Key.Length + fe.Value; "
        "        t := t + g(); "
        "      end if; "
        "      fe := d.Last(); "
        "      t := t + fe.Key.Length; "
        "    end for; "
        "    Console.WriteLine($\"{t}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// The SAME shape with the REASSIGNMENT BEFORE THE CAPTURE (the issue's
// `a13_reassign_before` variant): the capture then seeds the cell from the
// ALREADY-REASSIGNED entry, so the displaced Key is the one the reassignment
// overwrote in the local's slot alone.
//
// The program's own value: the closure yields "abc".Length (3) + the value (4)
// = 7 per iteration, and the reassigned entry's Key length is 3 — 200 × 10 =
// 2000.
std::string reassignBeforeCaptureRepro() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var d := new Dictionary<string, int>(); "
        "      d.Add(\"xy\", 9); "
        "      d.Add(\"abc\", 4); "
        "      var fe := d.First(); "
        "      fe := d.Last(); "
        "      if i >= 0 then "
        "        var g := lambda() => fe.Key.Length + fe.Value; "
        "        t := t + g(); "
        "      end if; "
        "      t := t + fe.Key.Length; "
        "    end for; "
        "    Console.WriteLine($\"{t}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// The OVER-RELEASE GUARD: a reassignment whose RIGHT-HAND SIDE is NOT a +1
// producer — a SELF-assignment, `fe := fe;`, on a CAPTURED local.
//
// WHY THIS SHAPE. The displaced-key release fires only when the reassignment
//'s RIGHT-HAND SIDE is a +1 PRODUCER (a terminal call that REBUILDS a fresh,
// independently-owned Key). A borrow RHS (another local's entry) leaves the
// slot holding a Key this frame does NOT own, so a release there would drop a
// reference this frame never took — and a CHAIN of such reassignments would
// release the borrowed Key. The self-assignment is the sharpest instance: the
// displaced Key and the slot's Key are the SAME pointer, so a release at the
// reassignment would take it to refcount 0 (the capture cell's own free would
// then release it a SECOND time — an over-release, which the runtime's §28.9
// check turns into an abort, and which AddressSanitizer reports as a
// heap-use-after-free).
//
// The program is CLEAN on the base (r30-c1 @ bc729a887) — the capture cell's
// own free discharges the Key exactly once — and MUST stay clean with the
// fix. The oracle is the checked one, so BOTH failure modes are caught: an
// over-release aborts the program (the exit-code / `ran` assertions), and a
// spurious leak shows up as a non-zero LeakSanitizer summary.
//
// The program's own value: the closure yields "xy".Length (2) + the value (9)
// = 11, and the self-assigned entry still reads 2 + 9 = 11 — 22.
std::string selfAssignRepro() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var d := new Dictionary<string, int>(); "
        "    d.Add(\"xy\", 9); "
        "    var fe := d.First(); "
        "    var g := lambda() => fe.Key.Length + fe.Value; "
        "    var t := g(); "
        "    fe := fe; "
        "    t := t + fe.Key.Length + fe.Value; "
        "    Console.WriteLine($\"{t}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

}  // namespace

// ---------------------------------------------------------------------------
// THE REGRESSION ROW — the issue's own repro, verbatim.
// ---------------------------------------------------------------------------
//
// RED on the base (r30-c1 @ bc729a887): "SUMMARY: AddressSanitizer: 7000
// byte(s) leaked in 400 allocation(s)" — 35 B per iteration (the 32 B
// `bz.string` header + the 3 B "xy" payload) of the DISPLACED Key.
// GREEN with the fix: clean.
BEZEL_TEST(dict_entry_key_reassign_capture_9372,
           first_captured_then_reassigned_leak_free) {
    JitResult r = runAotChecked(issueRepro());
    expectClean(r, 0, "2800\n");
}

// The REASSIGNMENT-BEFORE-THE-CAPTURE variant of the row above: the capture
// then seeds the cell from the already-reassigned entry, so the displaced Key
// is the one the reassignment overwrote in the local's slot alone.
//
// RED on the base (r30-c1 @ bc729a887): "SUMMARY: AddressSanitizer: 7000
// byte(s) leaked in 400 allocation(s)" — identical bytes.
// GREEN with the fix: clean.
BEZEL_TEST(dict_entry_key_reassign_capture_9372,
           reassigned_before_capture_leak_free) {
    JitResult r = runAotChecked(reassignBeforeCaptureRepro());
    expectClean(r, 0, "2000\n");
}

// The OVER-RELEASE GUARD: a reassignment from a BORROWED entry must not
// release anything.
//
// GREEN on the base (r30-c1 @ bc729a887) and GREEN with the fix. An
// over-release would abort the program (the runtime's §28.9 over-release
// check), so the exit-code assertion is the guard.
BEZEL_TEST(dict_entry_key_reassign_capture_9372,
           self_assignment_does_not_over_release) {
    JitResult r = runAotChecked(selfAssignRepro());
    expectClean(r, 0, "22\n");
}
