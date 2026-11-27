// fix #9588 (§19.3 *Case patterns* / §25 *Operator overloading* / §28.3
// *Producers* / §28.9 *Runtime-managed types*, v0.360): a by-value CHOICE
// parameter that the callee reads ONLY through a `case` scrutinee is treated
// as ESCAPING by `ValueParamEscapeWalker`, so the caller never releases its
// copy and a READ-ONLY operator / method leaks the operand.
//
// THE DEFECT. §25 declares an operator overload a `public static` METHOD
// ("Operators are declared as `public static` methods using the `operator`
// keyword"), so an operator call is a CALL: its operands are passed like
// arguments to a method (§28.3), BY VALUE, and a by-value pass retains
// nothing (§9.7 / §35.4) — the callee's copy SHARES the caller's +1. The
// caller's own scope-end release (§28.9) is safe exactly when the callee
// provably does not let the parameter outlive the call
// (`isCalleeValueParamNonEscaping` → `ValueParamEscapeWalker`).
//
// The walker had NO arm for a `case` SCRUTINEE: the scrutinee is an ordinary
// mention of the parameter, and the walker's identifier arm reads EVERY such
// mention as an ESCAPE. But a `case` over the parameter reads its
// DISCRIMINANT (the tag — a scalar) and binds the selected case's PAYLOAD
// into the arm's pattern bindings; the payload binding ALIASES the
// parameter's payload (the case-arm binding extracts the payload field RAW —
// no retain), so the ALIAS — not the discriminant read — is what can outlive
// the call.
//
// MEASURED on the base (r30-c1 @ 026617d10), 200 iterations, `bezelc
// --sanitize=address --link=system`: the operator form leaks 7600 B / 400
// allocations and the plain-method twin leaks the SAME 7600 B / 400
// allocations — §25 makes the two the same call, so the twin's identical
// figure is the proof that the gap is the shared walker's and not the
// operator path's. With the fix both are CLEAN.
//
// THE FIX. The walker admits the `case` scrutinee read (a discriminant read)
// and tracks the arm's PATTERN bindings as PAYLOAD ALIASES: a SCALAR payload
// copies into its binding (an `int` is a value) and is a safe read anywhere;
// a runtime-managed payload (a `string`) is aliased, so a use that hands the
// alias out — a store, a return, a capture, an onward pass — still ESCAPES,
// and the caller keeps its +1.
//
// ORACLE. The AOT family — `runAotChecked` (LeakSanitizer ON) for the two
// leak-free rows, `runAotCheckedLenient` for the escaping control (a payload
// stored into a CLASS FIELD leaks — the pre-existing class-field leak of
// #4277 / #9359 — so only the generated-code ASan net applies there). Every
// row asserts the program's own stdout and exit code, and the leak-free rows
// assert 0 allocations / 0 bytes, so a silent zero-fill cannot pass. Every
// row LOOPS (200 iterations, the issue's own repro) so the defect cannot hide
// under the sanitizer's noise.
//
// FAIL-WITHOUT. Rows 1 and 2 are RED on the base: the program leaks
// 7600 B / 400 allocations and LeakSanitizer fires, so the harness reports
// `ran == false`. Row 3 (the ESCAPING CONTROL) is green on the base — the
// base already treats the `case` as an escape — and is red under the
// plausible wrong fix this commit names: one that admits the `case`
// scrutinee read WITHOUT tracking the payload alias. Under that wrong fix
// the caller releases its copy at scope end while the copy the callee left
// behind still names the payload, and the control program's read of the
// stored field after the scope end is a heap-use-after-free.
// MEASURED (200 iterations, `bezelc --sanitize=address --link=system`): the
// wrong fix reports `AddressSanitizer: heap-use-after-free ... in
// bz$M.Holder$ReadF` on this program; with the fix it is clean.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0. The
// count is read with the harness's own parser
// (`bezel::test::aot_detail::parseLeakSummary`), the way the neighbouring
// leak rows read it.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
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

// THE ISSUE'S REPRO — the OPERATOR form (§25 / §28.3 / §28.9, v0.360).
// A `public static` operator overload whose body reads its by-value choice
// operand ONLY through a `case` scrutinee: `case a of Named(n) => n.Length,
// Num(k) => k`. The scrutinee read is a DISCRIMINANT read and the payload
// binding is read (`n.Length`), so the operand does not outlive the call and
// the caller's local must still be released at scope end.
//
// RED on the base (r30-c1 @ 026617d10): 7600 B / 400 allocations leak over
// the 200 iterations and LeakSanitizer fires (`ran == false`).
//
// The output is data-dependent on the payload's length (a `case` that always
// answered the `Num` arm would print 0, not 1000), so the row cannot pass on
// a program whose `case` was misread.
BEZEL_TEST(choice_case_param_escape_9588,
           readonly_choice_case_operator_operand_released_spec_28_9) {
    auto r = runAotChecked(
        "module M; import System; import System.Collections.Generic; "
        "public choice Tag Num(k: int), Named(n: string); "
        "  public static pure method operator +(a: Tag, b: Tag): int "
        "    => (case a of Named(n) => n.Length, Num(k) => k); "
        "end Tag; "
        "public class Holder "
        "  public _f: Tag := Tag.Num(0); "
        "  public method ReadF(): int => (case _f of Named(n) => n.Length, "
        "Num(k) => 0); "
        "end Holder; "
        "public class Store "
        "  public static readonly The: Holder := new Holder(); "
        "  public static method ReadG(): int => The.ReadF(); "
        "end Store; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      using var h := new Holder(); "
        "      do "
        "        var s := Tag.Named(\"p\" + (i + 1000).ToString()); "
        "        var t := Tag.Named(\"q\" + (i + 2000).ToString()); "
        "        total := total + (s + t); "
        "      end; "
        "      total := total + h.ReadF() + Store.ReadG(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// THE PLAIN-METHOD TWIN of the repro (§25: an operator overload IS a
// `public static` method, so the two spellings are the SAME call). The twin
// is the shape the walker's gap was found on — it leaks the SAME 7600 B /
// 400 allocations on the base — so the operator row above is not pinning an
// operator-only quirk.
//
// RED on the base (r30-c1 @ 026617d10): the same 7600 B / 400 allocations.
BEZEL_TEST(choice_case_param_escape_9588,
           readonly_choice_case_method_operand_released_spec_28_9) {
    auto r = runAotChecked(
        "module M; import System; import System.Collections.Generic; "
        "public choice Tag Num(k: int), Named(n: string); "
        "  public static pure method Add(a: Tag, b: Tag): int "
        "    => (case a of Named(n) => n.Length, Num(k) => k); "
        "end Tag; "
        "public class Holder "
        "  public _f: Tag := Tag.Num(0); "
        "  public method ReadF(): int => (case _f of Named(n) => n.Length, "
        "Num(k) => 0); "
        "end Holder; "
        "public class Store "
        "  public static readonly The: Holder := new Holder(); "
        "  public static method ReadG(): int => The.ReadF(); "
        "end Store; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      using var h := new Holder(); "
        "      do "
        "        var s := Tag.Named(\"p\" + (i + 1000).ToString()); "
        "        var t := Tag.Named(\"q\" + (i + 2000).ToString()); "
        "        total := total + Tag.Add(s, t); "
        "      end; "
        "      total := total + h.ReadF() + Store.ReadG(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// THE ESCAPING CONTROL — the `case` arm whose payload binding is HANDED OUT
// (§19.3 / §28.9, v0.360). The arm binds the choice's payload and builds a
// new choice from it (`Tag.Named(n)`), and the caller stores that choice
// into a CHOICE-typed class field — a field store of a value-shaped value is
// a RAW aggregate memcpy with NO retain (§35.4 / §9.7), so the field's copy
// ALIASES the caller's +1. The payload therefore DOES outlive the call: the
// caller must keep its +1, or the stored copy dangles.
//
// This row is the shape the fix must NOT admit. It is green on the base (the
// base treats every `case` mention as an escape) and green with the fix (the
// fix tracks the payload ALIAS, and handing the alias out is an escape), and
// it is RED under the plausible wrong fix this commit names — admitting the
// `case` scrutinee read WITHOUT tracking the payload alias: the caller's
// scope-end release then frees the payload the stored copy still names, and
// the control program's read of the stored field after the scope end is a
// heap-use-after-free (MEASURED: `AddressSanitizer: heap-use-after-free ...
// in bz$M.Holder$ReadF`).
//
// The oracle is the generated-code ASan net (use-after-free, out-of-bounds);
// the LEAK net stays off because a value stored into a CLASS FIELD leaks —
// the pre-existing class-field leak of #4277 / #9359, with no `case`
// involved.
BEZEL_TEST(choice_case_param_escape_9588,
           choice_case_payload_handed_out_control_spec_28_9) {
    auto r = runAotCheckedLenient(
        "module M; import System; import System.Collections.Generic; "
        "public choice Tag Num(k: int), Named(n: string); "
        "  public static method operator +(a: Tag, b: Tag): Tag "
        "    => (case a of Named(n) => Tag.Named(n), Num(k) => b); "
        "end Tag; "
        "public class Holder "
        "  public _f: Tag := Tag.Num(0); "
        "  public method ReadF(): int => (case _f of Named(n) => n.Length, "
        "Num(k) => 0); "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    using var h := new Holder(); "
        "    while i < 200 do "
        "      do "
        "        var s := Tag.Named(\"p\" + (i + 1000).ToString()); "
        "        h._f := s + Tag.Num(0); "
        "        total := total + 1; "
        "      end; "
        "      total := total + h.ReadF(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1200\n");
}

}  // namespace
