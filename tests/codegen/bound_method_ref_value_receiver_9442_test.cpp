// Regression tests for #9442 — a bound method reference over a VALUE-SHAPED
// receiver (a record, a copyable choice) took NO reference on the receiver's
// runtime-managed payload.
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ 09c810252).
//
// §27.6 (v0.359) binds a method reference over a value-shaped receiver "by
// copy for value-shaped receivers — a record, an enum, a copyable choice, …",
// and §9.4 (v0.340) says the same of a closure formed in the body: "a bound
// method reference over it (§27.6) — captures the fixed receiver value by
// copy, taken at the closure's formation into its heap capture cell (§27.5),
// as a bound reference captures a value-shaped receiver".
//
// A BY-COPY capture of a value that OWNS a runtime-managed reference (§28.9:
// a `string` payload) is a NEW HOLDER of that reference: it takes its own +1
// at the formation and drops it at the capture cell's death. The
// method-reference path did NEITHER half:
//
//   * the capture took no reference — `buildMethodClosureCell` stores the
//     receiver's VALUE verbatim in the env block and leaves the cell's
//     envdtor slot NULL — so the captured copy owned nothing;
//   * and the receiver local's own scope-end release was withheld, because
//     the capture read it as an ESCAPE (the #1747 receiver-taint: "a member
//     access whose member RUNS USER CODE receives `this` as a pointer to the
//     value struct and may copy the whole record into a longer-lived
//     location").
//
// ⇒ the payload leaks once per capture, and — where the receiver local's
// scope-end release IS armed (the capture outliving the local) — the
// captured copy is freed under the reader: a heap-use-after-free.
//
//   `issue9442_choice.bzl` (the issue's own repro): "SUMMARY: AddressSanitizer:
//   7600 byte(s) leaked in 400 allocation(s)" (200 × (32 B header + 6 B data)).
//   `issue9442_record.bzl` (the record twin): "7562 byte(s) leaked in 398
//   allocation(s)".
//   the reviewer's p09 / p10 probes: a heap-use-after-free in
//   `bz$M.Shape$Size` through `thunk$0`.
//
// THE FIX — three coordinated parts.
//
//   1. `src/codegen/LlvmBackend_Exprs.cpp` (the §27.6 method-reference
//      formation): the capture over a value-shaped receiver takes its OWN +1
//      on the receiver's runtime-managed payload and installs a per-shape env
//      disposer in the cell's envdtor slot, so the copy is a DISCIPLINED
//      alias — the twin of the lambda path's by-copy `this` capture (#6721)
//      and of the `string`-receiver method-reference path (#7518).
//
//   2. `src/codegen/LlvmBackend_Setup.cpp` (`StringEscapeWalker`): the
//      receiver read of a §27.6 METHOD REFERENCE is a SAFE read — the capture
//      owns a reference of its own, so the receiver local's scope-end release
//      stays armed. A method CALL is a different thing (it runs user code
//      with `this` pointing at the receiver's storage) and keeps the
//      conservative verdict.
//
//   3. `src/codegen/LlvmBackend_Assign.cpp` (`ValueParamEscapeWalker`) and
//      the choice walk's by-value argument pass: a choice local passed BY
//      VALUE to a callee that provably does not let the parameter outlive the
//      call is a CALL-BOUNDED BORROW, so the choice local's scope-end release
//      arms too.
//
// ORACLE: `runAotChecked` (the checked AOT oracle — the same one the
// neighbouring leak rows use, #8950) with the AddressSanitizer pass over the
// GENERATED module and LeakSanitizer at exit. Every row asserts the
// program's own output and exit value as well as the leak count, so a silent
// zero-fill cannot pass, and every row LOOPS (200 iterations inside the
// program, the issue's own repro), so a per-capture leak cannot hide under
// the sanitizer's noise.
//
// `runAotChecked` and not `runAot`: `runAot` runs every sanitized program
// with `ASAN_OPTIONS=detect_leaks=0` (support/force_sanitize.hpp's leak
// oracle note), so LSan never fires under it — the leak rows would be
// vacuous. `runAotChecked`'s documented contract IS dispose-exactly-once, and
// it is the oracle the neighbouring leak regression rows use.
//
// FAIL-WITHOUT / PASS-WITH. Every RED row below is RED on the base
// (r30-c1 @ 09c810252): the two repro rows leak (7600 B / 400 and
// 7562 B / 398 allocations), and the two use-after-free rows crash under
// AddressSanitizer. The two CONTROL rows are GREEN on the base — they pin
// the shapes the fix must NOT change.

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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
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

// The shared tail of the two repro rows: a fresh `string` payload per
// iteration ("p" + (i + 1000).ToString()), so every iteration leaks 38 B if
// the payload is not discharged (200 iterations → 7600 B).
constexpr const char* kMkSuffix = "\"p\" + (i + 1000).ToString()";

}  // namespace

// ---- ROW 1: the issue's own CHOICE repro, verbatim -------------------------
//
// A bound method reference over a CHOICE receiver, formed inside a callee
// that receives the choice BY VALUE, and stored in a class field so the
// reference outlives the call.
//
// RED on the base (r30-c1 @ 09c810252): "SUMMARY: AddressSanitizer: 7600
// byte(s) leaked in 400 allocation(s)". GREEN with the fix.
//
// The expected total: `h.Via(s)` returns 1 and `h.ReadG()` calls the
// captured `s.Size` — the payload "p1000".."p1199" is 5 characters long, so
// each iteration adds 1 + 5 = 6 and the sum is 200 × 6 = 1200.
BEZEL_TEST(bound_method_ref_value_receiver_9442,
           choice_receiver_bound_reference_owns_its_payload_spec_27_6_28_9) {
    const std::string source =
        "module M; import System;\n"
        "public choice Shape Circle(r: int), Named(n: string);\n"
        "  public method Size(): int => (case this of Named(n) => n.Length, "
        "Circle(r) => r);\n"
        "end Shape;\n"
        "public class Holder\n"
        "  public _g: (() -> int)? := null;\n"
        "  public method Via(v: Shape): int\n"
        "    _g := v.Size;\n"
        "    return 1;\n"
        "  end Via;\n"
        "  public method ReadG(): int => _g!();\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      using var h := new Holder();\n"
        "      do\n"
        "        var s := Shape.Named(" + std::string(kMkSuffix) + ");\n"
        "        total := total + h.Via(s);\n"
        "      end;\n"
        "      total := total + h.ReadG();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "1200\n");
}

// ---- ROW 2: the issue's own RECORD repro, verbatim -------------------------
//
// The record twin of row 1 — the same shape over a `record` receiver, with
// the reference formed in the SAME scope as the receiver (so the receiver's
// own scope-end release is the one that has to stay armed).
//
// RED on the base (r30-c1 @ 09c810252): "SUMMARY: AddressSanitizer: 7562
// byte(s) leaked in 398 allocation(s)". GREEN with the fix.
//
// The expected total: each iteration's `n.Desc` is $"{Name}:{Age}" —
// "p1000".."p1199" plus ":30" is 8 characters — so the sum is 200 × 8 =
// 1600.
BEZEL_TEST(bound_method_ref_value_receiver_9442,
           record_receiver_bound_reference_owns_its_payload_spec_27_6_28_9) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Desc(): string => $\"{Name}:{Age}\";\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        var m: () -> string := n.Desc;\n"
        "        total := total + m().Length;\n"
        "      end;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "1600\n");
}

// ---- ROW 3: the capture outlives the receiver's REASSIGNMENT --------------
//
// The reviewer's p09 probe: the receiver is reassigned AFTER the capture, so
// the reassignment's release of the old payload must not free the string the
// captured copy still reads.
//
// RED on the base (r30-c1 @ 09c810252): a heap-use-after-free in
// `bz$M.Shape$Size` through `thunk$0`. GREEN with the fix.
//
// The expected total: `f()` reads the FIRST payload ("this-is-a-fairly-long-
// heap-string-number-" is 41 characters, plus the 1..3 digits of i) and
// `s.Size()` reads the SECOND (i + 1000, always 4 digits → 45 characters).
// So the sum is (10×42 + 90×43 + 100×44) + 200×45 = 8690 + 9000 = 17690.
BEZEL_TEST(bound_method_ref_value_receiver_9442,
           choice_receiver_reassigned_after_the_capture_stays_alive_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public choice Shape Circle(r: int), Named(n: string);\n"
        "  public method Size(): int => (case this of Named(n) => n.Length, "
        "Circle(r) => r);\n"
        "end Shape;\n"
        "public class Program\n"
        "  private static method Mk(i: int): string => "
        "\"this-is-a-fairly-long-heap-string-number-\" + i.ToString();\n"
        "  public static method Main()\n"
        "    var t := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var s := Shape.Named(Mk(i));\n"
        "      var f: () -> int := s.Size;\n"
        "      s := Shape.Circle(1);\n"
        "      s := Shape.Named(Mk(i + 1000));\n"
        "      t := t + f() + s.Size();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(t);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "17690\n");
}

// ---- ROW 4: the capture outlives the receiver's SCOPE ------------------------
//
// The reviewer's p10 probe: the reference is formed inside a `do` block and
// called AFTER the block, so the receiver local's scope-end release fires
// while the captured copy is still live.
//
// RED on the base (r30-c1 @ 09c810252): a heap-use-after-free in
// `bz$M.Shape$Size` through `thunk$0`. GREEN with the fix.
//
// The expected total: the payload is read twice per iteration (once inside
// the block, once after it), so the sum is 2 × (10×42 + 90×43 + 100×44) =
// 2 × 8690 = 17380.
BEZEL_TEST(bound_method_ref_value_receiver_9442,
           choice_receiver_outliving_the_local_scope_stays_alive_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public choice Shape Circle(r: int), Named(n: string);\n"
        "  public method Size(): int => (case this of Named(n) => n.Length, "
        "Circle(r) => r);\n"
        "end Shape;\n"
        "public class Program\n"
        "  private static method Mk(i: int): string => "
        "\"this-is-a-fairly-long-heap-string-number-\" + i.ToString();\n"
        "  public static method Main()\n"
        "    var t := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var f: () -> int := lambda() => 0;\n"
        "      do\n"
        "        var s := Shape.Named(Mk(i));\n"
        "        f := s.Size;\n"
        "        t := t + f();\n"
        "      end;\n"
        "      t := t + f();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(t);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "17380\n");
}

// ---- CONTROL 1: the CALL spelling over the same value-shaped receiver -------
//
// GREEN on the base, GREEN with the fix: the fix relaxes the METHOD
// REFERENCE's receiver read, and the CALL spelling must keep its conservative
// verdict (a call runs user code with `this` pointing at the receiver's
// storage, and that code may copy the value into a longer-lived location).
// The row pins that the call form still answers the member AND that the
// receiver's payload is still discharged exactly once.
BEZEL_TEST(bound_method_ref_value_receiver_9442,
           control_choice_receiver_call_form_still_answers_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public choice Shape Circle(r: int), Named(n: string);\n"
        "  public method Size(): int => (case this of Named(n) => n.Length, "
        "Circle(r) => r);\n"
        "end Shape;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var s := Shape.Named(" + std::string(kMkSuffix) + ");\n"
        "      total := total + s.Size();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    // 200 × 5 (the payload "p1000".."p1199" is 5 characters long).
    expectClean(runAotChecked(source), 0, "1000\n");
}

// ---- CONTROL 2: a value-shaped receiver with NO runtime-managed payload -----
//
// GREEN on the base, GREEN with the fix: a record whose only field is an `int`
// owns nothing (§35.4 rule 3 — a payload whose declared type is not a
// runtime-managed reference type is classification-NEUTRAL), so the capture
// has nothing to take a reference on. The row pins that the fix does not
// manufacture a release (or a retain) for a payload-free value.
BEZEL_TEST(bound_method_ref_value_receiver_9442,
           control_payload_free_record_receiver_is_clean_spec_35_4) {
    const std::string source =
        "module M; import System;\n"
        "public record P(Age: int)\n"
        "  public method Twice(): int => Age * 2;\n"
        "end P;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var p := new P(i);\n"
        "      var f: () -> int := p.Twice;\n"
        "      total := total + f();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    // 200 × (2 × i) for i = 0..199 = 2 × 19900 = 39800.
    expectClean(runAotChecked(source), 0, "39800\n");
}
