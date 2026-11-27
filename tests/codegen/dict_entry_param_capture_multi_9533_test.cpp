// Codegen — fix-forward #9533 (§27.5 *Closures* / §28.9 *Runtime-managed
// types* / §28.11 *Collection element ownership*, v0.360): the captured
// `DictionaryEntry<string,V>` PARAMETER's reference must be the CAPTURE's own
// in EVERY capture shape, and the caller's rebuilt Key must be discharged by
// the CALLER.
//
// THE DEFECT THIS FILE PINS (review r43-rev-m231-9533, FINDING 1). The first
// #9533 commit made a captured `DictionaryEntry<string,V>` PARAMETER take a
// reference of its own at the capture site — but the retain was gated on
// `ce.freeCellInEnvdtor`, the flag that says "this envdtor is the CELL's free
// site" (the sole-holder proof). That flag is FALSE for a parameter captured
// by MORE THAN ONE lambda, by a lambda inside a LOOP, and by a
// not-definitely-escaping lambda — and in exactly those shapes the callee's
// copy of the entry is a RAW aggregate copy that mints no reference of its
// own. The caller's new post-call release of the unbound temporary's rebuilt
// Key (the #8267 discharge) then freed the only reference the closure held:
// a heap-use-after-free, read in the closure and freed in `main`.
//
// THE FIX — ONE PREDICATE, TWO SIDES. A PARAMETER capture of a string-keyed
// `DictionaryEntry` takes a reference of its own and its envdtor gives exactly
// that one back, in EVERY shape. The `string` parameter twin (#2689 / #9069)
// already worked that way — "N captures ⇒ N retains ⇒ N envdtor releases,
// leaving the caller's +1 untouched" — and this shape now follows it. The
// capture's retain and the envdtor's discharge are gated on the SAME terms
// (`ce.sym != nullptr` — a PARAMETER capture — plus the string-keyed
// `DictionaryEntry` type), so they agree one for one.
//
// THE CALLER'S HALF. The caller's rebuilt Key is the CALLER's reference
// (§28.11's indexer-get row: the copy-out holds the runtime-managed
// reference), so the caller discharges it — at its scope end for a named
// local, at the call's K8 boundary for an unbound temporary. The scope-end
// discharge is armed only when the callee provably lets no copy of its
// by-value parameter outlive the call: a capture is not an escape (the
// capture takes a reference of its own), a `.Key` / `.Value` read is a read,
// and a store, a return and an onward pass ARE escapes. A callee whose body
// the compiler cannot see answers "escapes" — the leak direction, which is
// the safe one.
//
// ORACLE. `runAotChecked` — the AOT path with the AddressSanitizer leg over
// the GENERATED module and LeakSanitizer at exit. The rows assert the
// program's own stdout and exit value as well, so a silent zero-fill cannot
// pass, and they LOOP (200 calls inside the program), so a per-call leak
// cannot hide under the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. The four bug rows are RED on the first #9533
// commit (16baea7d9, the state the review measured): the three capture-shape
// rows abort under the AddressSanitizer leg (`r.ran` false), and the
// named-local row fails its leak assertion (7000 byte(s) leaked in 400
// allocation(s) — 35 B per call). All four are GREEN with this fix-forward.

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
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
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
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

// ---------------------------------------------------------------------------
// THE REVIEW'S REPRO — b3: the callee captures the parameter on BOTH return
// branches, so the parameter is captured by TWO lambdas and neither of them is
// the sole holder of its capture cell.
// ---------------------------------------------------------------------------
//
// The caller passes the dict TERMINAL TEMPORARY (`d.First()`), whose rebuilt
// Key the callee borrows. On the first #9533 commit the two captures took NO
// reference of their own (the retain was gated on the cell's free site, and
// two captures share one cell) while the caller's post-call discharge freed
// the Key: `AddressSanitizer: heap-use-after-free ... in lam$0`, freed in
// `main`.
//
// Per iteration: 2 (the Key's length) on the even branch, 9 + 2 (the Value and
// the Key's length) on the odd one, and 8 (the unrelated dictionary's key) —
// 100 iterations each, plus 8 per iteration → 200 + 1100 + 1600 = 2900.
std::string twoReturnsTemp() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Make(fe: DictionaryEntry<string, int>, flag: bool): () -> int "
        "    if flag then "
        "      return lambda() => fe.Key.Length; "
        "    end if; "
        "    return lambda() => fe.Value + fe.Key.Length; "
        "  end Make; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var j in 0 ..< 200 do "
        "      var d := new Dictionary<string, int>(); "
        "      d.Add(\"xy\", 9); "
        "      var g := Make(d.First(), j mod 2 = 0); "
        "      var junk := new Dictionary<string, int>(); "
        "      junk.Add(\"zzzzzzzz\", 1); "
        "      var jf := junk.First(); "
        "      total := total + g() + jf.Key.Length; "
        "    end for; "
        "    Console.WriteLine($\"{total}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// ---------------------------------------------------------------------------
// b1: the callee captures the parameter in TWO closures and stores them in an
// ARRAY — both closures outlive the call.
// ---------------------------------------------------------------------------
//
// Per iteration: 2 (the first closure) + 9 (the second) + 8 (the unrelated
// dictionary's key) = 19 → 3800 over 200 iterations.
std::string twoEscapingTemp() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Fill(fe: DictionaryEntry<string, int>, l: Array<() -> int>): int "
        "    l.Add(lambda() => fe.Key.Length); "
        "    l.Add(lambda() => fe.Value); "
        "    return 0; "
        "  end Fill; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var j in 0 ..< 200 do "
        "      var d := new Dictionary<string, int>(); "
        "      d.Add(\"xy\", 9); "
        "      var l := new Array<() -> int>(); "
        "      Fill(d.First(), l); "
        "      var junk := new Dictionary<string, int>(); "
        "      junk.Add(\"zzzzzzzz\", 1); "
        "      var jf := junk.First(); "
        "      for var g in l do "
        "        total := total + g(); "
        "      end for; "
        "      total := total + jf.Key.Length; "
        "    end for; "
        "    Console.WriteLine($\"{total}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// ---------------------------------------------------------------------------
// b2: the callee captures the parameter in a closure INSIDE A LOOP — the
// capture site runs twice, and the guarded capture cell is shared by both
// iterations' closures.
// ---------------------------------------------------------------------------
//
// Per iteration: (2 + 0) + (2 + 1) + 8 (the unrelated dictionary's key) = 13
// → 2600 over 200 iterations.
std::string loopCapturingTemp() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Fill(fe: DictionaryEntry<string, int>, l: Array<() -> int>): int "
        "    for var i in 0 ..< 2 do "
        "      l.Add(lambda() => fe.Key.Length + i); "
        "    end for; "
        "    return 0; "
        "  end Fill; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var j in 0 ..< 200 do "
        "      var d := new Dictionary<string, int>(); "
        "      d.Add(\"xy\", 9); "
        "      var l := new Array<() -> int>(); "
        "      Fill(d.First(), l); "
        "      var junk := new Dictionary<string, int>(); "
        "      junk.Add(\"zzzzzzzz\", 1); "
        "      var jf := junk.First(); "
        "      for var g in l do "
        "        total := total + g(); "
        "      end for; "
        "      total := total + jf.Key.Length; "
        "    end for; "
        "    Console.WriteLine($\"{total}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// ---------------------------------------------------------------------------
// a6: the NAMED-LOCAL shape — the caller keeps the entry in a local and reads
// it after the call, so the caller's +1 is the caller's to discharge.
// ---------------------------------------------------------------------------
//
// The `DictionaryEntry<string,string>` twin: the entry's Key AND its Value
// are runtime-managed references, and the caller reads both after the call.
//
// Per iteration: 2 + 3 (the closure) + 2 + 3 (the caller's own read) = 10 →
// 2000 over 200 iterations.
//
// MEASURED: RED on the first #9533 commit — "SUMMARY: AddressSanitizer:
// 7000 byte(s) leaked in 400 allocation(s)" (the caller's rebuilt Key, 35 B
// per call). The base's envdtor over-discharged that reference, so the base
// was clean by accident. GREEN with this fix-forward.
std::string namedLocalStrVal() {
    return
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Make(fe: DictionaryEntry<string, string>): () -> int "
        "    return lambda() => fe.Key.Length + fe.Value.Length; "
        "  end Make; "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var j in 0 ..< 200 do "
        "      var d := new Dictionary<string, string>(); "
        "      d.Add(\"xy\", \"abc\"); "
        "      var fe := d.First(); "
        "      var g := Make(fe); "
        "      total := total + g(); "
        "      total := total + fe.Key.Length + fe.Value.Length; "
        "    end for; "
        "    Console.WriteLine($\"{total}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// ---------------------------------------------------------------------------
// THE BOUNDARY CONTROL — a callee whose body the compiler CANNOT answer for.
//
// The call is DISPATCHED through an INTERFACE (§12.1: the body that runs is
// the receiver's runtime implementation), so the callee-body walk cannot
// prove that the parameter does not outlive the call. The caller's +1 keeps
// no owner and the rebuilt Key LEAKS — the leak-over-UAF direction.
//
// MEASURED (200 calls): 7000 byte(s) leaked in 400 allocation(s) — the
// rebuilt Key's header and payload, 35 B per call.
//
// Per iteration: 2 + 9 (the closure) + 2 (the caller's own read) = 13 → 2600
// over 200 iterations.
std::string interfaceDispatchedCallee() {
    return
        "module M; "
        "import System; "
        "public interface IFactory "
        "  method Make(fe: DictionaryEntry<string, int>): () -> int; "
        "end IFactory; "
        "public class Factory : IFactory "
        "  public constructor() end constructor; "
        "  public method Make(fe: DictionaryEntry<string, int>): () -> int "
        "    return lambda() => fe.Key.Length + fe.Value; "
        "  end Make; "
        "end Factory; "
        "public class Program "
        "  public static method Main(): int "
        "    var total := 0; "
        "    var f: IFactory := new Factory(); "
        "    for var j in 0 ..< 200 do "
        "      var d := new Dictionary<string, int>(); "
        "      d.Add(\"xy\", 9); "
        "      var fe := d.First(); "
        "      var g := f.Make(fe); "
        "      total := total + g(); "
        "      total := total + fe.Key.Length; "
        "    end for; "
        "    Console.WriteLine($\"{total}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// ---------------------------------------------------------------------------
// THE IMPORTED-CALLEE CONTROL — the review's a12 shape, verbatim.
//
// The callee lives in an IMPORTED library (§2.4: a library object with its
// own embedded public interface), so the compiler cannot see its body at all.
// The library's `Make` captures the parameter, so the closure holds a
// reference of its own (the capture retain) and the CALLER's +1 has no owner:
// the rebuilt Key LEAKS. `Util.Use(d.First())` — an unbound temporary handed
// to an imported callee — leaks the same way, because the post-call
// discharge is armed only for a callee the compiler can vouch for.
//
// MEASURED (200 calls): 14000 byte(s) leaked in 800 allocation(s) — 7000 for
// the named local's rebuilt Key and 7000 for the unbound temporary's.
//
// Per iteration: 11 (the closure) + 11 (Util.Use(fe)) + 11 (Util.Use(d.First()))
// + 2 (the caller's own read) = 35 → 7000 over 200 iterations.
//
// ORACLE. The crash-freedom oracle: the AddressSanitizer leg over BOTH
// generated modules stays ON (a use-after-free would fire) and LeakSanitizer
// stays OFF (the shape leaks, by design — this is the leak direction, not a
// defect). This is `runAotModulesImpl` with `detect_leaks=0`, the arm
// tests/support/aot_support.hpp's own note describes for a two-module row.
JitResult runAotModulesLenient(const std::vector<ModuleSource>& modules,
                                std::string_view entry) {
    bezel::codegen::CodegenOptions opts{};
    opts.checkedContracts = true;
    opts.sanitizeAddress = true;
    return bezel::test::runAotModulesImpl(
        modules, entry, "runAotModulesLenient", opts,
        "detect_leaks=0:exitcode=99:abort_on_error=0");
}

}  // namespace

// ---------------------------------------------------------------------------
// THE BUG ROWS — the capture shapes whose reference must be the capture's own.
// ---------------------------------------------------------------------------

// The review's REPRO: the parameter is captured by TWO lambdas, the caller
// passes the unbound temporary, and the closure reads the Key after the
// caller's discharge. RED on 16baea7d9 — "heap-use-after-free ... in lam$0",
// freed in `main`. GREEN with the fix-forward.
BEZEL_TEST(dict_entry_param_capture_multi_9533,
           two_returns_capturing_the_parameter_read_the_key_after_the_call) {
    JitResult r = runAotChecked(twoReturnsTemp());
    expectClean(r, 0, "2900\n");
}

// Two closures stored into an array — both outlive the call.
BEZEL_TEST(dict_entry_param_capture_multi_9533,
           two_escaping_closures_capturing_the_parameter_stay_clean) {
    JitResult r = runAotChecked(twoEscapingTemp());
    expectClean(r, 0, "3800\n");
}

// A closure captured inside a loop — the capture site runs twice and the
// guarded capture cell is shared by both iterations' closures.
BEZEL_TEST(dict_entry_param_capture_multi_9533,
           loop_captured_closure_takes_its_own_reference) {
    JitResult r = runAotChecked(loopCapturingTemp());
    expectClean(r, 0, "2600\n");
}

// The NAMED-LOCAL shape: the caller's rebuilt Key is the caller's to
// discharge, so it must not leak.
BEZEL_TEST(dict_entry_param_capture_multi_9533,
           named_local_rebuilt_key_is_discharged_by_the_caller) {
    JitResult r = runAotChecked(namedLocalStrVal());
    expectClean(r, 0, "2000\n");
}

// ---------------------------------------------------------------------------
// THE BOUNDARY CONTROLS — the callees the compiler cannot vouch for. The
// caller's +1 has no owner there, so the rebuilt Key LEAKS: the leak-over-UAF
// direction, and the same verdict an IMPORTED callee gets. The rows pin the
// shape — a change that discharged the caller's +1 for such a callee would
// show up here as a use-after-free, which the ASan leg catches.
// ---------------------------------------------------------------------------

// A call DISPATCHED through an interface: the compiler cannot tell which
// implementation runs, so the callee-body walk cannot answer for it.
BEZEL_TEST(dict_entry_param_capture_multi_9533,
           interface_dispatched_callee_keeps_the_leak_direction) {
    JitResult r = runAotCheckedLenient(interfaceDispatchedCallee());
    didNotCrash(r, 0, "2600\n");
}

// The review's a12 shape verbatim: the callee is in an IMPORTED library, so
// its body is not available at all. The named local's rebuilt Key leaks, and
// so does the unbound temporary's — the leak direction, never a crash.
BEZEL_TEST(dict_entry_param_capture_multi_9533,
           imported_callee_keeps_the_leak_direction) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", R"BZ(
module Lib;
import System;
public class Util
  public static method Make(fe: DictionaryEntry<string, int>): () -> int
    return lambda() => fe.Key.Length + fe.Value;
  end Make;
  public static method Use(fe: DictionaryEntry<string, int>): int
    return fe.Value + fe.Key.Length;
  end Use;
end Util;
)BZ"});
    mods.push_back({"M", R"BZ(
module M;
import System;
import Lib;
public class Program
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var d := new Dictionary<string, int>();
      d.Add("xy", 9);
      var fe := d.First();
      var g := Util.Make(fe);
      total := total + g() + Util.Use(fe) + Util.Use(d.First());
      total := total + fe.Key.Length;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZ"});
    JitResult r = runAotModulesLenient(mods, "M");
    didNotCrash(r, 0, "7000\n");
}
