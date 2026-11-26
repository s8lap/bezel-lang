// Regression tests for #9492 — a bound method reference formed OVER `this`
// (`this.Desc`, or the bare `Desc`) inside a value-shaped type's OWN method
// and RETURNED still leaked the receiver's string payload.
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ b0f735958).
//
// §27.6 (v0.360) binds a method reference over a value-shaped receiver "by
// copy for value-shaped receivers — a record, an enum, a copyable choice, …",
// and §9 ("Value receivers are borrows", v0.360) says the same of the
// receiver of a member body: "in every instance member body of a value kind
// … `this` binds a borrow of the receiver value", while a bound method
// reference formed there "captures the fixed receiver value by copy, taken at
// the closure's formation into its heap capture cell".
//
// A BY-COPY capture of a value that OWNS a runtime-managed reference (§28.9:
// a `string` payload) is a NEW HOLDER of that reference: it takes its own +1
// at the formation and drops it at the capture cell's death. #9442 gave that
// discipline to a reference formed over a LOCAL, a PARAMETER or a FIELD —
// the `this` / bare-member spelling inside the type's OWN method was left
// out, and it leaked in two halves:
//
//   1. the capture took NO reference and installed NO env disposer — the
//      receiver's VALUE was stored in the env block verbatim with a NULL
//      envdtor slot, so the captured copy was an UNOWNED alias of the
//      caller's payload: a heap-use-after-free wherever the closure outlives
//      the receiver;
//   2. the receiver's own scope-end release was withheld, because the member
//      CALL that reaches the capture site trips the #1747 receiver-taint
//      ("a member access whose member RUNS USER CODE receives `this` as a
//      pointer to the value struct and may copy the whole record into a
//      longer-lived location") — so the producer's +1 was orphaned.
//
// ⇒ the receiver's string payload leaks once per formation.
//
//   issue #9492 Repro 1 (choice, a TEMPORARY receiver): "SUMMARY:
//   AddressSanitizer: 7690 byte(s) leaked in 400 allocation(s)".
//   issue #9492 Repro 2 (record, `this.Desc` and the bare `Desc`): "7600
//   byte(s) leaked in 400 allocation(s)".
//   this lane's measurement of the record spelling: 7562 B / 398 allocs.
//
// THE FIX — two coordinated parts.
//
//   1. `src/codegen/LlvmBackend_Exprs.cpp` (the §27.6 method-reference
//      formation): the capture over `this` / over the bare member spelling
//      takes its OWN +1 on the receiver's runtime-managed payload and
//      installs the per-shape env disposer in the cell's envdtor slot, so
//      the copy is a DISCIPLINED alias — the twin of #9442's capture
//      ownership for the other receivers.
//
//   2. `src/codegen/LlvmBackend_Assign.cpp` (`ValueParamEscapeWalker`, in
//      its new RECEIVER mode) + `src/codegen/LlvmBackend_Setup.cpp` (the
//      `StringEscapeWalker` receiver-taint arm): a member CALL on a
//      value-shaped receiver whose callee leaves NO unowned alias of the
//      receiver's payload behind keeps the receiver's scope-end release
//      armed. The callee-body verdict is narrow: the receiver is mentioned
//      ONLY through a §27.6 method reference over it (whose capture is
//      disciplined, part 1), and any other mention — a field read spelled
//      `this.F`, the receiver value itself, a lambda over it, an iterator's
//      frame, an async member — keeps the conservative escape.
//
// ORACLE: `runAotChecked` (the checked AOT oracle — the same one the
// neighbouring leak rows use, #8950) with the AddressSanitizer pass over the
// GENERATED module and LeakSanitizer at exit. Every row asserts the
// program's own output and exit value as well as the leak count, so a
// silent zero-fill cannot pass, and every row LOOPS (200 iterations inside
// the program, the issue's own repro), so a per-capture leak cannot hide
// under the sanitizer's noise.
//
// `runAotChecked` and not `runAot`: `runAot` runs every sanitized program
// with `ASAN_OPTIONS=detect_leaks=0` (support/force_sanitize.hpp's leak
// oracle note), so LSan never fires under it — the leak rows would be
// vacuous. `runAotChecked`'s documented contract IS dispose-exactly-once, and
// it is the oracle the neighbouring leak regression rows use.
//
// FAIL-WITHOUT / PASS-WITH. Every RED row below is RED on the base
// (r30-c1 @ b0f735958) — proved mechanically by rebuilding the base
// compiler and re-running this file with the results cache off; see the
// commit message for the measured byte/alloc counts. The CONTROL rows are
// GREEN on the base — they pin the shapes the fix must NOT change.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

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

// The shared payload of the leak rows: a fresh `string` payload per
// iteration ("p" + (i + 1000).ToString()), so every iteration leaks the
// payload if it is not discharged (200 iterations → 7600 B / 400 allocs on
// the base).
constexpr const char* kMkSuffix = "\"p\" + (i + 1000).ToString()";

}  // namespace

// ---- ROW 1: `this.Desc` formed inside the record's OWN method, RETURNED ----
//
// The issue's Repro 2, first spelling: the bound method reference is formed
// over `this` inside the record's own method and returned, so the closure
// outlives the receiver local (`n` dies at the end of the `do` block).
//
// RED on the base (r30-c1 @ b0f735958): "SUMMARY: AddressSanitizer: 7600
// byte(s) leaked in 400 allocation(s)". GREEN with the fix.
//
// The expected total: `Desc` is $"{Name}:{Age}" — the payload "p1000"..
// "p1199" (5 characters) plus ":30" is 8 characters — so the sum is
// 200 × 8 = 1600.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           record_this_member_reference_owns_its_payload_spec_27_6_28_9) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Desc(): string => $\"{Name}:{Age}\";\n"
        "  public method Self(): () -> string => this.Desc;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var f: () -> string := lambda() => \"\";\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        f := n.Self();\n"
        "      end;\n"
        "      total := total + f().Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "1600\n");
}

// ---- ROW 2: the BARE `Desc` spelling, formed inside the record's OWN method --
//
// The issue's Repro 2, second spelling: the same reference written as the
// bare member name, which resolves to the receiver's own member (§9 "Value
// receivers are borrows": "a bare member read resolving to the receiver").
// The bare spelling never reached #9442's capture-ownership block at all,
// so it leaked on its own account.
//
// RED on the base (r30-c1 @ b0f735958): "SUMMARY: AddressSanitizer: 7600
// byte(s) leaked in 400 allocation(s)". GREEN with the fix.
//
// The expected total: the same 200 × 8 = 1600.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           record_bare_member_reference_owns_its_payload_spec_27_6_28_9) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Desc(): string => $\"{Name}:{Age}\";\n"
        "  public method Self(): () -> string => Desc;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var f: () -> string := lambda() => \"\";\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        f := n.Self();\n"
        "      end;\n"
        "      total := total + f().Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "1600\n");
}

// ---- ROW 3: `this.Size` formed inside the CHOICE's OWN method, RETURNED ----
//
// The issue's Repro 1, the shape that does NOT depend on a temporary
// receiver: a choice local `s`, the reference formed over `this` inside the
// choice's own method and returned, the closure invoked after the local's
// scope has ended.
//
// RED on the base (r30-c1 @ b0f735958): the choice's string payload leaks
// (7600 B / 400 allocs). GREEN with the fix.
//
// The expected total: `Size` answers the payload's length — "p1000"..
// "p1199" is 5 characters — so the sum is 200 × 5 = 1000.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           choice_this_member_reference_owns_its_payload_spec_27_6_28_9) {
    const std::string source =
        "module M; import System;\n"
        "public choice Shape Circle(r: int), Named(n: string);\n"
        "  public method Size(): int => (case this of Named(n) => n.Length, "
        "Circle(r) => r);\n"
        "  public method Ref(): () -> int\n"
        "    var f: () -> int := this.Size;\n"
        "    return f;\n"
        "  end Ref;\n"
        "end Shape;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var f: () -> int := lambda() => 0;\n"
        "      do\n"
        "        var s := Shape.Named(" + std::string(kMkSuffix) + ");\n"
        "        f := s.Ref();\n"
        "      end;\n"
        "      total := total + f();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "1000\n");
}

// ---- ROW 4: the BARE `Size` spelling inside the choice's OWN method --------
//
// The bare spelling's choice twin of row 3.
//
// RED on the base (r30-c1 @ b0f735958): the choice's string payload leaks
// (7600 B / 400 allocs). GREEN with the fix.
//
// The expected total: 200 × 5 = 1000.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           choice_bare_member_reference_owns_its_payload_spec_27_6_28_9) {
    const std::string source =
        "module M; import System;\n"
        "public choice Shape Circle(r: int), Named(n: string);\n"
        "  public method Size(): int => (case this of Named(n) => n.Length, "
        "Circle(r) => r);\n"
        "  public method Ref(): () -> int\n"
        "    var f: () -> int := Size;\n"
        "    return f;\n"
        "  end Ref;\n"
        "end Shape;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var f: () -> int := lambda() => 0;\n"
        "      do\n"
        "        var s := Shape.Named(" + std::string(kMkSuffix) + ");\n"
        "        f := s.Ref();\n"
        "      end;\n"
        "      total := total + f();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "1000\n");
}

// ---- ROW 5: the reference STORED in a field, outliving the receiver -------
//
// The closure is stored in a class field and invoked after the receiver
// local's scope has ended — the shape in which the capture cell's env
// disposer is what discharges the captured copy (§28.9: "the copy's
// runtime-managed payload must be released with the closure"). The member
// returns an INT, so the row is about the CAPTURED COPY's payload, not
// about the closure call's own result.
//
// RED on the base (r30-c1 @ b0f735958): the captured copy owns nothing (no
// +1, no env disposer) and the receiver's own release is withheld, so the
// record's payload leaks (7600 B / 400 allocs). GREEN with the fix.
//
// The expected total: `Len` answers the payload's length — 5 characters —
// so the sum is 200 × 5 = 1000.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           record_this_member_reference_stored_outlives_the_receiver_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Len(): int => Name.Length;\n"
        "  public method Self(): () -> int => this.Len;\n"
        "end N;\n"
        "public class Holder\n"
        "  public _g: (() -> int)? := null;\n"
        "  public method ReadG(): int => _g!();\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      using var h := new Holder();\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        h._g := n.Self();\n"
        "      end;\n"
        "      total := total + h.ReadG();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "1000\n");
}

// ---- ROW 6: the choice twin of row 5 ---------------------------------------
//
// RED on the base (r30-c1 @ b0f735958): the choice's string payload leaks
// (7600 B / 400 allocs). GREEN with the fix.
//
// The expected total: 200 × 5 = 1000.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           choice_this_member_reference_stored_outlives_the_receiver_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public choice Shape Circle(r: int), Named(n: string);\n"
        "  public method Size(): int => (case this of Named(n) => n.Length, "
        "Circle(r) => r);\n"
        "  public method Ref(): () -> int\n"
        "    var f: () -> int := this.Size;\n"
        "    return f;\n"
        "  end Ref;\n"
        "end Shape;\n"
        "public class Holder\n"
        "  public _g: (() -> int)? := null;\n"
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
        "        h._g := s.Ref();\n"
        "      end;\n"
        "      total := total + h.ReadG();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "1000\n");
}

// ---- ROW 7: the member CALL over a value-shaped receiver -------------------
//
// The other half of the leak: the member CALL that REACHES the capture site
// (`n.Self()`) trips the #1747 receiver-taint, and the taint withholds the
// receiver local's own scope-end release — so the producer's +1 on the
// record's payload is orphaned even when the callee never captures
// anything. The fix's receiver-escape verdict re-arms that release for a
// callee that leaves no unowned alias behind.
//
// RED on the base (r30-c1 @ b0f735958): the record's payload leaks (7600 B
// / 400 allocs). GREEN with the fix.
//
// The expected total: `Desc` is $"{Name}:{Age}" — 8 characters — so the sum
// is 200 × 8 = 1600.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           member_call_over_a_value_receiver_releases_the_receiver_spec_28_9) {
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
        "        total := total + n.Desc().Length;\n"
        "      end;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "1600\n");
}

// ---- CONTROL 1: a value-shaped receiver with NO runtime-managed payload ---
//
// GREEN on the base, GREEN with the fix: a record whose only field is an
// `int` owns nothing (§35.4 rule 3 — a payload whose declared type is not a
// runtime-managed reference type is classification-NEUTRAL), so the capture
// has nothing to take a reference on. The row pins that the fix does not
// manufacture a release (or a retain) for a payload-free value.
//
// The expected total: `Twice` answers 2 × Age, and 2 × (0 + 1 + … + 199) =
// 2 × 19900 = 39800.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           control_payload_free_record_receiver_is_clean_spec_35_4) {
    const std::string source =
        "module M; import System;\n"
        "public record P(Age: int)\n"
        "  public method Twice(): int => Age * 2;\n"
        "  public method Self(): () -> int => this.Twice;\n"
        "end P;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var f: () -> int := lambda() => 0;\n"
        "      do\n"
        "        var p := new P(i);\n"
        "        f := p.Self();\n"
        "      end;\n"
        "      total := total + f();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "39800\n");
}

// ---- CONTROL 2: a callee that DOES leave the receiver's payload behind ----
//
// GREEN on the base, GREEN with the fix: the fix's receiver-escape verdict
// is NARROW — a callee that mentions the receiver in any other way (here: a
// LAMBDA in the callee body, which captures the receiver and whose capture
// cell may outlive the call) keeps the conservative #1747 verdict, so the
// receiver's payload stays with the caller. The row pins that the
// conservative direction still answers correctly and does not crash: a
// wrongly-lifted taint would release the payload while the closure still
// reads it, and the forced-ASan leg would report the use-after-free.
//
// The row is asserted on `runAot` (NOT `runAotChecked`) on purpose: the
// conservative verdict deliberately withholds the receiver's release, so the
// payload is NOT released here — that is the priced direction, and the row
// pins the behaviour, not the absence of the leak. `runAot` runs with
// `ASAN_OPTIONS=detect_leaks=0` (support/force_sanitize.hpp's leak oracle
// note), so the leak is silent while a use-after-free — what a wrongly-lifted
// taint would produce — is still reported by the AddressSanitizer leg (the
// forced-ASan sweep turns the generated code instrumented suite-wide).
//
// The expected total: `Len` answers the payload's length — 5 characters —
// so the sum is 200 × 5 = 1000.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           control_escaping_callee_keeps_the_conservative_receiver_verdict) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Len(): int => Name.Length;\n"
        "  public method Make(): () -> int\n"
        "    var g: () -> int := lambda() => Name.Length;\n"
        "    return g;\n"
        "  end Make;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var f: () -> int := lambda() => 0;\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        f := n.Make();\n"
        "      end;\n"
        "      total := total + f();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAot(source);
    didNotCrash(r, 0, "1000\n");
}

// ---- ROW 10: a BARE CALL to a member of the receiver's own type -----------
//
// The review's probe `q1_bare_call_dup` (r43-rev-m208-9492): a record's
// `Dup(): N => this` and `Outer(): N => Dup()` — the second is a BARE CALL —
// and a caller that keeps the result (`keep := n.Outer()`), lets the
// receiver local die, and then reads the kept copy.
//
// The bare-identifier arm of the receiver-mode escape walk reads a bare name
// that resolves to a value-shaped method of the receiver as a §27.6 METHOD
// REFERENCE — a VALUE position reading, whose capture takes its own +1
// (§28.9) and is discharged by the cell's env disposer. In CALL position the
// same name is a CALL: user code runs with `this` pointing at the receiver's
// storage and may copy the receiver's VALUE (its un-retained payload) into a
// longer-lived location — the #1747 concern.
//
// RED on the tip this row corrects (de62018ce): the bare call was admitted as
// a method reference, so the callee was judged receiver-non-escaping, the
// caller's scope-end release was re-armed, and the raw copy the callee
// returned dangled — "ERROR: AddressSanitizer: heap-use-after-free … READ of
// size 8 … in main" (the program died before it could print). On the BASE
// (r30-c1 @ b0f735958) the same program LEAKS 7562 B / 398 allocs and prints
// 1000 — the fix turned a leak into a use-after-free.
//
// GREEN with the fix-forward: the bare CALL escapes (the conservative
// direction), so the receiver's payload stays with the caller and the kept
// copy is never a dangling one.
//
// The row does NOT assert dispose-exactly-once: the conservative verdict
// deliberately withholds the receiver's scope-end release (that is the #1747
// taint, and it is the direction the BASE takes for this program too), so the
// receiver's payload is not discharged. What the row pins is the memory
// SAFETY of the shape: the program answers, and it never uses the receiver's
// payload after the receiver's release.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           bare_call_to_a_receiver_member_never_uses_the_freed_payload_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method Outer(): N => Dup();\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new N(\"z\", 1);\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        keep := n.Outer();\n"
        "      end;\n"
        "      total := total + keep.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAotChecked(source);
    const std::string text = diagnosticText(r);
    // The program answered before any sanitizer report (a use-after-free
    // kills it mid-loop, so the output is empty).
    BEZEL_EXPECT_EQ(r.stdoutText, "1000\n");
    // No memory-safety violation: the receiver's payload is not used after
    // the receiver's release.
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("heap-use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("double-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// fix-forward 2 #9492: the memory-SAFETY oracle of the rows below. Each
// program's callee keeps the conservative receiver verdict (the #1747 taint
// withholds the receiver's scope-end release, as on the base), so the
// payload LEAKS by design and the row does not assert dispose-exactly-once.
// What it pins: the checked leg really ran, the program printed its whole
// answer, and AddressSanitizer reported no use-after-free / double-free.
namespace {
void expectNoUseOfFreedPayload(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("heap-use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("double-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}
}  // namespace

// ---- ROW 11: a LOCAL method reference over the receiver, then CALLED -----
//
// The ff1 review's r6a (r43-rev-m208-9492-ff1): `var f: () -> N := Dup;
// return f();` inside the record's own method. Invoking the reference runs
// `Dup` on the CAPTURED copy (§27.6 "by copy"; §9 "Value receivers are
// borrows": `this` binds a borrow of it), and `Dup(): N => this` hands back a
// raw copy of the captured payload — the caller's receiver's own payload.
// The capture cell dies at the end of `Outer`, so that copy is an unowned
// alias (§28.9): the callee's receiver ESCAPES, and the caller's scope-end
// release of `n` must stay withheld.
//
// RED on 5904659a9 (the first fix-forward): "heap-use-after-free … in main"
// — the receiver-mode escape walk admitted the reference in the local's
// initializer AND its later invocation. GREEN with fix-forward 2. On the base
// (b0f735958) the program only leaks, and the conservative verdict keeps that
// leak here, so the row pins memory SAFETY (the output and the absence of any
// AddressSanitizer report), not dispose-exactly-once.
//
// The expected total: "p1000".."p1199" is 5 characters — 200 × 5 = 1000.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           local_method_reference_then_called_never_uses_the_freed_payload_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method Outer(): N\n"
        "    var f: () -> N := Dup;\n"
        "    return f();\n"
        "  end Outer;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new N(\"z\", 1);\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        keep := n.Outer();\n"
        "      end;\n"
        "      total := total + keep.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n");
}

// ---- ROW 12: the `this.Dup` spelling of row 11 ----------------------------
//
// The ff1 review's r6b: `var f: () -> N := this.Dup; return f();`. Same
// reading, same verdict (an ESCAPE). RED on 5904659a9 (heap-use-after-free in
// main), GREEN with fix-forward 2; the base only leaks.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           this_member_reference_local_then_called_never_uses_the_freed_payload_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method Outer(): N\n"
        "    var f: () -> N := this.Dup;\n"
        "    return f();\n"
        "  end Outer;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new N(\"z\", 1);\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        keep := n.Outer();\n"
        "      end;\n"
        "      total := total + keep.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n");
}

// ---- ROW 13: both spellings in one program ---------------------------------
//
// The ff1 review's r6: the bare `Dup` and the `this.Dup` spelling, each bound
// to a local and called, over the SAME receiver in one iteration. RED on
// 5904659a9 (heap-use-after-free in main), GREEN with fix-forward 2; the base
// only leaks. The expected total: 200 × (5 + 5) = 2000.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           both_local_method_reference_spellings_called_never_use_the_freed_payload_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method Outer(): N\n"
        "    var f: () -> N := Dup;\n"
        "    return f();\n"
        "  end Outer;\n"
        "  public method Outer3(): N\n"
        "    var f: () -> N := this.Dup;\n"
        "    return f();\n"
        "  end Outer3;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new N(\"z\", 1);\n"
        "      var keep2 := new N(\"y\", 1);\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        keep := n.Outer();\n"
        "        keep2 := n.Outer3();\n"
        "      end;\n"
        "      total := total + keep.Name.Length + keep2.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "2000\n");
}

// ---- ROW 14: a RETURNED reference whose method returns the receiver ------
//
// `Outer(): () -> N => Dup;` — the reference is only returned (a direct
// read), but INVOKING it hands back a raw copy of the captured payload, and
// the caller invokes it (`keep := g();`) while the cell `g` and the receiver
// `n` both die at the inner scope's end. So the reference is admitted only
// when its result cannot alias the captured payload (unit, a scalar, a
// `string`); `Dup`'s result is the record itself, so the callee's receiver
// ESCAPES. RED on 5904659a9 (heap-use-after-free in main), GREEN with
// fix-forward 2; the base only leaks.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           returned_receiver_returning_reference_called_by_the_caller_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method Outer(): () -> N => Dup;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new N(\"z\", 1);\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        var g := n.Outer();\n"
        "        keep := g();\n"
        "      end;\n"
        "      total := total + keep.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n");
}

// ---- ROW 15: a reference over the receiver passed as an ARGUMENT ---------
//
// `Outer(): N => Apply(Dup);` with `Apply(h: () -> N): N => h();` — the
// argument position is not a direct read: the callee of the argument invokes
// it. RED on 5904659a9 (heap-use-after-free in main), GREEN with
// fix-forward 2; the base only leaks.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           receiver_reference_passed_as_an_argument_never_uses_the_freed_payload_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public static method Apply(h: () -> N): N => h();\n"
        "  public method Outer(): N => Apply(Dup);\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new N(\"z\", 1);\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        keep := n.Outer();\n"
        "      end;\n"
        "      total := total + keep.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n");
}

// ---- ROW 16: a BARE read of a nested record field, returned -------------
//
// `Get(): In2 => Inner;` — §9 "Value receivers are borrows" reads a bare `X`
// resolving to the receiver's storage as `this.X`, and the value of a
// record-typed field is the receiver's own payload, un-retained. The first
// fix's receiver mode did not look at bare storage reads at all, so `Get`
// was judged receiver-non-escaping. RED on 5904659a9 (heap-use-after-free in
// main), GREEN with fix-forward 2; the base only leaks.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           bare_nested_record_field_return_never_uses_the_freed_payload_spec_9) {
    const std::string source =
        "module M; import System;\n"
        "public record In2(S: string)\n"
        "end In2;\n"
        "public record N(Name: string, Inner: In2)\n"
        "  public method Get(): In2 => Inner;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new In2(\"z\");\n"
        "      do\n"
        "        var n := new N(\"a\", new In2(" + std::string(kMkSuffix) + "));\n"
        "        keep := n.Get();\n"
        "      end;\n"
        "      total := total + keep.S.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n");
}

// ---- ROW 17: a BARE read of a COMPUTED property that returns `this` ------
//
// `property Me: N => this;` and `Outer(): N => Me;` — the getter is user code
// over the receiver, exactly a bare call. RED on 5904659a9
// (heap-use-after-free in main), GREEN with fix-forward 2; the base only
// leaks.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           bare_computed_property_returning_the_receiver_never_uses_the_freed_payload_spec_9) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public property Me: N => this;\n"
        "  public method Outer(): N => Me;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new N(\"z\", 1);\n"
        "      do\n"
        "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
        "        keep := n.Outer();\n"
        "      end;\n"
        "      total := total + keep.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n");
}
