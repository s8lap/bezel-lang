// Codegen — fix #9373 (§27.5 *Closures* / §28.9 *Runtime-managed types* /
// §28.11 *Collection element ownership*, v0.360): the capture CELL of a
// PARAMETER captured by a closure inside a LOOP BODY was never reclaimed —
// 16 B per call for a `DictionaryEntry<string,V>` capture, 8 B for a
// `string` capture, 4 B for an `int` capture.
//
// THE DEFECT. §27.5: "Captured variables are heap-allocated in a closure
// object" — the cell is a heap allocation, and §28.9's runtime management of
// the closure object is what reclaims it. A parameter's capture cell is
// allocated by `boxLocalSlot`, which picks the FRESH or the GUARDED strategy
// by asking whether a `StoreInst` to the slot sits in the CURRENT basic block.
// A parameter's store is the PROLOGUE's, so the guarded strategy is taken
// whenever the capture site is not in the entry block — and a capture inside
// a loop body is never in it. The guarded strategy allocates the cell ONCE
// (behind a null check on an entry-block holder) and REUSES it across the
// loop's iterations.
//
// The scope-end reclaim for that cell lives in `lowerLambda`'s captured-
// PARAMETER admission, and it was gated on
//
//     (!wasGuardedParam || loopStack_.empty())
//
// — #3403's backward-edge proof, which is about a FREE AT THE CAPTURE SITE'S
// SCOPE END: with a loop above the capture site, one cell is shared by every
// iteration's closure, so a free at the capture site's scope end would free
// the cell at the end of the FIRST iteration and every later iteration would
// read a freed cell (#3435's double-free hazard). With that gate, a guarded
// parameter captured inside a loop got NO scope-end entry at all, so the cell
// was reclaimed by NOBODY: one cell per call, on every exit.
//
// MEASURED on the base (r30-c1 @ 1ba97aa6e), the #9373 issue's literal repro
// family, 200 calls, under ASan/LSan (`scripts/agent_check.sh --probe --asan`):
//
//   Direct leak of 3200 byte(s) in 200 object(s) allocated from:  #0 calloc
//   SUMMARY: AddressSanitizer: 3200 byte(s) leaked in 200 allocation(s).
//
// 16 B per call — the `{ ptr Key, i32 Value }` struct the cell holds by
// value (the `DictionaryEntry<string,int>` capture), allocated by the
// null-guarded `calloc` in the method's own frame and freed by nobody. The
// `int` twin of the same shape measures 4 B per call and the `string` twin
// 8 B — #8998's exact signature, which is why #8998's issue and #9373's are
// the same defect.
//
// THE FIX. The backward-edge proof is not about the STORAGE CLASS but about
// WHERE the free fires: the free must not fire at the capture site's scope
// end, and it does not have to. #8984's deferral already registers a
// PARAMETER's capture-cell free in the scope the PARAMETER IS DECLARED IN
// (the body's ROOT scope) whenever the capture site is deeper than that —
// `consumeLastLambdaCapturedCells` sees `ce.isParam` with
// `disposeStack_.size() > capturedParamDeclScopeDepthHere()` and registers a
// `boxedCellFreeDeferred` entry there. A parameter is visible ONLY in the
// scope it is declared in, so every read through the cell — the #3403
// hazard's read included — has happened by the time that scope ends, and the
// free fires ONCE (the root scope ends once), after the loop.
//
// So the gate is relaxed for the PARAMETER case: the entry is created for a
// guarded parameter captured inside a loop, and #8984's deferral places the
// free in the parameter's declaring scope. The #694 / #3426 envdtor cell-free
// arms keep their own `loopStack_.empty()` proof — a backward edge above the
// capture site means N envs share one cell, so no single envdtor may free it
// — and this change touches the SCOPE-END arm only.
//
// THE EDGES. A method with an `ensures` clause is DECLINED: the clause reads
// the parameter after the body's disposals (§22.16), so the free cannot be
// placed in the body's root scope — the same decline the #7611 refcount
// route records.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. The rows assert
// the program's own output and exit value as well as the leak count, so a
// silent zero-fill cannot pass, and they LOOP (200 calls inside the
// program), so the 16 B/iteration leak cannot hide under the sanitizer's
// noise.
//
// FAIL-WITHOUT / PASS-WITH. The three leak rows are RED on the base
// (r30-c1 @ 1ba97aa6e): 3200 B / 200 allocations (the `DictionaryEntry`
// capture), 1600 B / 200 (the `string` capture) and 800 B / 200 (the `int`
// capture). All three are GREEN with the fix.
//
// THE TWO BOUNDARY CONTROLS. The issue's literal repro (a string-keyed
// `DictionaryEntry<string,V>`) still leaks its rebuilt Key — 35 B per call —
// and that leak is NOT this fix's: the caller's local is the Key's owner, and
// the escape walk declines the caller's scope-end Key release because the
// argument is passed elsewhere (#9400's filed defect; it needs no capture at
// all). That row therefore runs on the LENIENT oracle and pins the CRASH
// shape: a fix that freed the cell at the CAPTURE SITE's scope end (the
// plausible wrong fix) would free the shared cell at the end of the first
// iteration and every later iteration would read a freed cell — a
// heap-use-after-free, which the ASan leg catches even with leak detection
// off. The second control is the ESCAPING captured parameter, which must
// stay clean: a fix that freed the cell twice would abort the program with
// the runtime's over-release check or trip ASan's double-free detector.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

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

// The issue's VALUE SHAPE with an INT key: the capture cell holds the
// `{ i32 Key, ptr Value }` struct by value, and NOTHING else in the program
// holds a runtime-managed reference the compiler has to discharge — the
// entry's Key is a plain `int` — so this shape isolates the CELL leak.
//
// The capture site is inside the loop body of the method that OWNS the
// parameter (the guarded-boxing path), and the caller calls the method 200
// times, so the leak is 200 x 16 B.
//
// The program's own value: "zz".Length = 2 per call, 200 calls → 400.
std::string dictEntryIntKeyRepro() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Use(fe: DictionaryEntry<int, string>, n: int): int "
        "    var t := 0; "
        "    for var i in 0 ..< n do "
        "      if i mod 2 = 0 then "
        "        var g := lambda() => fe.Value.Length; "
        "        t := t + g(); "
        "      end if; "
        "    end for; "
        "    return t; "
        "  end Use; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var j in 0 ..< 200 do "
        "      var d := new Dictionary<int, string>(); "
        "      d.Add(7, \"zz\"); "
        "      var fe := d.First(); "
        "      total := total + Use(fe, 2); "
        "    end for; "
        "    Console.WriteLine($\"{total}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// The `string` PARAMETER twin — #2689's captured-string shape, and the
// family #8998's issue measured. The capture cell holds the `string` pointer
// (8 B); the capture's own retain and the envdtor's release balance (§28.9),
// so the cell is the ONLY residue.
//
// "xy1".Length = 3 per call, 200 calls → 600.
std::string stringParamRepro() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Use(s: string, n: int): int "
        "    var t := 0; "
        "    for var i in 0 ..< n do "
        "      if i mod 2 = 0 then "
        "        var g := lambda() => s.Length; "
        "        t := t + g(); "
        "      end if; "
        "    end for; "
        "    return t; "
        "  end Use; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var j in 0 ..< 200 do "
        "      total := total + Use($\"xy{1}\", 2); "
        "    end for; "
        "    Console.WriteLine($\"{total}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// The `int` PARAMETER twin — #8998's exact signature (4 B per call).
//
// 3 + 1 = 4 per call, 200 calls → 800.
std::string intParamRepro() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Use(p: int, n: int): int "
        "    var t := 0; "
        "    for var i in 0 ..< n do "
        "      if i mod 2 = 0 then "
        "        var g := lambda() => p + 1; "
        "        t := t + g(); "
        "      end if; "
        "    end for; "
        "    return t; "
        "  end Use; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var j in 0 ..< 200 do "
        "      total := total + Use(3, 2); "
        "    end for; "
        "    Console.WriteLine($\"{total}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// THE ISSUE'S LITERAL REPRO, verbatim — a string-keyed
// `DictionaryEntry<string,int>` PARAMETER captured by a closure in a loop,
// 200 calls. Its rebuilt Key still leaks (35 B per call): the Key's owner is
// the CALLER's local, and the escape walk declines the caller's scope-end Key
// release because the argument is passed elsewhere (#9400's filed defect,
// which needs no capture at all). This row therefore pins the CRASH shape on
// the LENIENT oracle (leak detection off, the ASan leg still on).
//
// "xy".Length (2) + 9 = 11 per call, 200 calls → 2200.
std::string issueRepro() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Use(fe: DictionaryEntry<string, int>, n: int): int "
        "    var t := 0; "
        "    for var i in 0 ..< n do "
        "      if i mod 2 = 0 then "
        "        var g := lambda() => fe.Key.Length + fe.Value; "
        "        t := t + g(); "
        "      end if; "
        "    end for; "
        "    return t; "
        "  end Use; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var j in 0 ..< 200 do "
        "      var d := new Dictionary<string, int>(); "
        "      d.Add(\"xy\", 9); "
        "      var fe := d.First(); "
        "      total := total + Use(fe, 2); "
        "    end for; "
        "    Console.WriteLine($\"{total}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// The ESCAPING captured parameter — the shape whose cell the ENVDTOR frees
// (#694's sole-holder proof), so it must stay clean: a fix that freed the
// cell twice would abort the program with the runtime's over-release check
// or trip ASan's double-free detector.
//
// "xy".Length (2) + 9 = 11.
std::string escapingParamRepro() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Make(fe: DictionaryEntry<string, int>): () -> int "
        "    return lambda() => fe.Key.Length + fe.Value; "
        "  end Make; "
        "  public static method Main(): int "
        "    var d := new Dictionary<string, int>(); "
        "    d.Add(\"xy\", 9); "
        "    var g := Make(d.First()); "
        "    Console.WriteLine($\"{g()}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

}  // namespace

// ---------------------------------------------------------------------------
// THE LEAK ROWS — the guarded capture cell of a PARAMETER captured inside a
// loop body.
// ---------------------------------------------------------------------------
//
// RED on the base (r30-c1 @ 1ba97aa6e): "SUMMARY: AddressSanitizer: 3200
// byte(s) leaked in 200 allocation(s)" — 16 B per call, the cell.
// GREEN with the fix: clean.
BEZEL_TEST(dict_entry_param_capture_cell_leak_9373,
           dict_entry_param_captured_in_loop_reclaims_the_capture_cell) {
    JitResult r = runAotChecked(dictEntryIntKeyRepro());
    expectClean(r, 0, "400\n");
}

// The `string` twin: RED on the base with 1600 B / 200 allocations (8 B per
// call), GREEN with the fix.
BEZEL_TEST(dict_entry_param_capture_cell_leak_9373,
           string_param_captured_in_loop_reclaims_the_capture_cell) {
    JitResult r = runAotChecked(stringParamRepro());
    expectClean(r, 0, "600\n");
}

// The `int` twin — #8998's exact signature: RED on the base with 800 B / 200
// allocations (4 B per call), GREEN with the fix.
BEZEL_TEST(dict_entry_param_capture_cell_leak_9373,
           int_param_captured_in_loop_reclaims_the_capture_cell) {
    JitResult r = runAotChecked(intParamRepro());
    expectClean(r, 0, "800\n");
}

// ---------------------------------------------------------------------------
// THE BOUNDARY CONTROLS.
// ---------------------------------------------------------------------------

// The issue's literal repro: the cell leak is gone; the rebuilt Key's own
// 35 B is #9400's filed defect (the caller's scope-end Key release is
// declined because the argument is passed elsewhere). The row pins the
// program's value and the absence of a CRASH — the ASan leg still runs, so a
// fix that freed the shared cell at the capture site's scope end (the
// plausible wrong fix) would die here with a heap-use-after-free.
BEZEL_TEST(dict_entry_param_capture_cell_leak_9373,
           issue_repro_runs_and_the_shared_cell_is_freed_once) {
    JitResult r = runAotCheckedLenient(issueRepro());
    didNotCrash(r, 0, "2200\n");
}

// The ESCAPING captured parameter stays clean — the cell is freed by the
// ENVDTOR there (#694's sole-holder proof), and this fix must not free it a
// second time.
BEZEL_TEST(dict_entry_param_capture_cell_leak_9373,
           escaping_captured_param_stays_clean_no_double_release) {
    JitResult r = runAotChecked(escapingParamRepro());
    expectClean(r, 0, "11\n");
}
