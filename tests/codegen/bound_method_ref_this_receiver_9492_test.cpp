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

// ---- THE INVOCATION CHANNEL: a reference whose method STASHES `this` -----
//
// The rows below pin the r43-rev-c102-9492-ff2 review's REJECT of the second
// fix-forward (d395f9c16). §27.6 (v0.360) binds a method reference over a
// value-shaped receiver "by copy for value-shaped receivers", so the capture
// cell holds its own +1 on the receiver's payload (§28.9). Invoking the
// reference runs the named method with `this` bound to the CAPTURED copy
// (§9.4 *Value receivers are borrows*: "`this` binds a borrow of the receiver
// value"), and a method whose RESULT is unit or a scalar can still store
// `this` into a longer-lived location it reaches — here a parameter's field,
// `h._n := this`. That raw copy is the caller's receiver's payload,
// un-retained.
//
// d395f9c16 admitted such a reference whenever its RESULT was unit / scalar
// / non-null string, so the callee `Outer` (which only RETURNS the
// reference) was judged receiver-non-escaping and the caller's scope-end
// release of `n` was re-armed: once `n` and the cell are both released,
// `h._n` dangles. RED on d395f9c16: "heap-use-after-free … in main". On the
// base (b0f735958) the same programs only LEAK (the #1747 taint withholds
// `n`'s release) and print 1000.
//
// GREEN with fix-forward 3: a reference over the receiver is admitted only
// when its NAMED METHOD's own body is itself receiver-non-escaping under the
// same walk (recursively). `Stash`'s body mentions `this` raw, so `Stash`
// escapes, so `Outer` escapes, and the receiver's payload stays with the
// caller — the base's verdict. The rows therefore pin memory SAFETY (the
// whole output, and no AddressSanitizer report), not dispose-exactly-once.
//
// The expected total: "p1000".."p1199" is 5 characters — 200 × 5 = 1000
// (the `int` row's `Stash` answers 0, which adds nothing).
namespace {
// LeakSanitizer's byte count (0 when it printed no summary); prints it.
unsigned long long leakedBytes(const std::string& text) {
    unsigned long long bytes = 0, allocs = 0;
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs))
        return 0ull;
    std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
              << bytes << " byte(s) leaked\n";
    return bytes;
}

void expectNoUseOfFreedPayload(const JitResult& r, const std::string& out,
                               unsigned long long maxLeakBytes) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("heap-use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("double-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    // The measured leak is the row's CEILING (#9952): a leak that grows fails.
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

// The shared program: a `Holder` the stashed copy lands in, a record whose
// `Stash` stores `this` into it, the `Outer` spelling under test, and a
// caller that lets the receiver die before reading the stash.
std::string stashProgram(const std::string& stash, const std::string& outer,
                         const std::string& invoke) {
    return "module M; import System;\n"
           "public class Holder\n"
           "  public _n: N? := null;\n"
           "end Holder;\n"
           "public record N(Name: string, Age: int)\n" +
           stash + outer +
           "end N;\n"
           "public class Program\n"
           "  public static method Main()\n"
           "    var i := 0;\n"
           "    var total := 0;\n"
           "    while i < 200 do\n"
           "      using var h := new Holder();\n"
           "      do\n"
           "        var n := new N(" + std::string(kMkSuffix) + ", 30);\n"
           "        var g := n.Outer();\n" +
           invoke +
           "      end;\n"
           "      total := total + h._n!.Name.Length;\n"
           "      i := i + 1;\n"
           "    end;\n"
           "    Console.WriteLine(total);\n"
           "  end Main;\n"
           "end Program;\n";
}

const char* kUnitStash =
    "  public method Stash(h: Holder): ()\n"
    "    h._n := this;\n"
    "  end Stash;\n";
}  // namespace

// The review's s1_unit_stash: a UNIT-result reference, returned as the
// expression body of `Outer`, invoked by the caller.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           returned_unit_reference_that_stashes_the_receiver_never_dangles_spec_27_6) {
    expectNoUseOfFreedPayload(
        runAotChecked(stashProgram(
            kUnitStash,
            "  public method Outer(): (Holder) -> () => Stash;\n",
            "        g(h);\n")),
        "1000\n", 7600ull);
}

// The review's s1c_scalar_stash: the same channel through a SCALAR-result
// method (`Stash` answers 0 after storing `this`).
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           returned_scalar_reference_that_stashes_the_receiver_never_dangles_spec_27_6) {
    expectNoUseOfFreedPayload(
        runAotChecked(stashProgram(
            "  public method Stash(h: Holder): int\n"
            "    h._n := this;\n"
            "    return 0;\n"
            "  end Stash;\n",
            "  public method Outer(): (Holder) -> int => Stash;\n",
            "        total := total + g(h);\n")),
        "1000\n", 7600ull);
}

// The review's s1d_local_then_return: the `this.Stash` spelling bound to a
// function-typed LOCAL first, and the local returned.
BEZEL_TEST(bound_method_ref_this_receiver_9492,
           local_unit_reference_that_stashes_the_receiver_returned_never_dangles_spec_27_6) {
    expectNoUseOfFreedPayload(
        runAotChecked(stashProgram(
            kUnitStash,
            "  public method Outer(): (Holder) -> ()\n"
            "    var f: (Holder) -> () := this.Stash;\n"
            "    return f;\n"
            "  end Outer;\n",
            "        g(h);\n")),
        "1000\n", 7600ull);
}
