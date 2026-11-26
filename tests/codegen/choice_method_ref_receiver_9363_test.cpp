// fix #9363 (§27.6 *Method references*, v0.359; §35.2 / §35.7, v0.359):
// a BOUND METHOD REFERENCE over a by-value CHOICE receiver SEGVs when it is
// called after the forming frame has returned.
//
// THE DEFECT. §27.6: "instance methods (the instance is captured at
// formation — by reference for class- or interface-typed receivers, by copy
// for value-shaped receivers — a record, an enum, a copyable choice, a
// non-owning inline array, a primitive, the unit value, and the two
// identity-free reference values, `string` and a function value …)". A CHOICE
// is a value-shaped receiver, so the reference captures the choice's VALUE.
//
// The capture is right; the THUNK that reads it back was not. The env block of
// a method-reference cell holds the receiver's value verbatim
// (`buildMethodClosureCell`: `store %choice.Shape %4, ptr %6` — the choice
// struct, 16 B), but the thunk loaded the receiver with the DEFAULT
// `thisLoadTy = ptrTy()` — the class/interface shape — and so read the choice
// struct's leading bytes (the TAG) as a POINTER and dereferenced it:
//
//   %1 = load ptr, ptr %0          ; the TAG word of the captured choice
//   %2 = call i32 @"bz$M.Shape$Size"(ptr %1)
//
// MEASURED on the base (r30-c1 @ 6ddec30b2): `AddressSanitizer: SEGV on
// unknown address 0x0000bfff8000` in `bz$M.Shape$Size` ← `thunk$0` ←
// `bz$M.Holder$ReadG` ← `main`; the bogus `this` was 0x0000000200000001 (the
// tag word) and 0xbfff8000 is ASan's shadow address for it.
//
// The RECORD arm (#5237) and the ENUM arm (#6836) of the same `if/else` chain
// both read their value-shaped receiver correctly; the CHOICE arm was missing.
//
// THE FIX. `Emitter::makeMethodThunk` (src/codegen/LlvmBackend_Layout.cpp):
//
//   * the thunk body gains a CHOICE arm beside the record/enum arms — the
//     choice struct is loaded out of the env and the callee receives the
//     ADDRESS of a fresh spill (§35.2 / #2047: a choice's instance method
//     takes `this` as a pointer to a spilled copy of the value, the record
//     convention); and
//   * the formation site loads the receiver's VALUE out of `currentThis_`
//     when the receiver was lowered as a pointer — the bare-name spelling
//     inside the choice's own method (`Size`, and `this.Size`), where the
//     capture would otherwise hold the receiver's ADDRESS and so read the
//     dead frame (MEASURED on the base: the case match over the clobbered tag
//     raised MatchFailureException).
//
// ORACLE. The AOT family (`runAotChecked*` / `runAotModulesChecked` — the
// shipping AOT path, never the deprecated in-process JIT harness) for every
// row. The rows whose program holds a runtime-managed payload run under
// `runAotCheckedLenient` (the AddressSanitizer net over the GENERATED module
// stays on, the LeakSanitizer oracle is off — see the separate defect below);
// the rows whose program holds none run under the STRICT oracle and assert
// the leak count is zero. Every row asserts the program's own stdout and exit
// code, so a silent zero-fill cannot pass, and the first row LOOPS (200
// iterations, the issue's own repro) so the defect cannot hide under the
// sanitizer's noise.
//
// A KNOWN, SEPARATE DEFECT (not this issue): the captured choice holds a
// `string` payload, and the capture neither takes its own reference on it nor
// lets the local's scope-end release run — the string leaks, 38 B per
// iteration. The RECORD twin leaks identically (a record's `string` field
// captured by a bound method reference), so the defect is the value-shaped
// receiver capture's discharge discipline and not the choice's thunk; it is
// filed separately. The rows whose program holds such a payload therefore
// run under `runAotCheckedLenient` — the AddressSanitizer net over the
// GENERATED module (use-after-free, out-of-bounds) stays ON, the
// LeakSanitizer oracle is off because that separate defect would fail the
// row. The rows whose program holds NO runtime-managed payload run under the
// STRICT oracle and assert the leak count is zero.
//
// FAIL-WITHOUT. Every row is RED on the base (r30-c1 @ 6ddec30b2): the rows
// that form the reference over a choice die with the SEGV above (the program
// never reaches its `Console.WriteLine`), and the bare-name row exits 70 with
// the MatchFailureException. GREEN with the fix.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;
using bezel::test::runAotModulesChecked;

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

// The issue's own choice: a copyable choice (a `string` payload is
// classification-neutral, §35.4 rule 3 — so the choice is value-like and
// copyable, and §27.6 admits the reference). The declaration is left OPEN so
// a caller can add its own members before the closing `end Shape;`.
const char kChoiceDecl[] =
    "public choice Shape Circle(r: int), Named(n: string); "
    "  public method Size(): int => "
    "    (case this of Named(n) => n.Length, Circle(r) => r); ";

// THE ISSUE'S REPRO, verbatim (§27.6, v0.359). A bound method reference over
// a by-value CHOICE PARAMETER, stored in a class field; the callee returns;
// the stored function value is called afterwards.
//
// RED on the base (r30-c1 @ 6ddec30b2): the program died with
// `AddressSanitizer: SEGV on unknown address 0x0000bfff8000` in
// `bz$M.Shape$Size` ← `thunk$0` and printed NOTHING; the expected output is
// `1200` (200 iterations × (1 from `Via` + 5 from the captured choice's
// `Named` payload length)).
BEZEL_TEST(choice_method_ref_receiver_9363,
           repro_choice_param_captured_in_a_field_spec_27_6) {
    auto r = runAotCheckedLenient(
        "module M; import System; "
        "public choice Shape Circle(r: int), Named(n: string); "
        "  public method Size(): int => "
        "    (case this of Named(n) => n.Length, Circle(r) => r); "
        "end Shape; "
        "public class Holder "
        "  public _g: (() -> int)? := null; "
        "  public method Via(v: Shape): int "
        "    _g := v.Size; "
        "    return 1; "
        "  end Via; "
        "  public method ReadG(): int => _g!(); "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      using var h := new Holder(); "
        "      do "
        "        var s := Shape.Named(\"p\" + (i + 1000).ToString()); "
        "        total := total + h.Via(s); "
        "      end; "
        "      total := total + h.ReadG(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1200\n");
}

// The TWIN SPELLINGS inside the choice's own method: `this.Size` and the bare
// `Size`. The bare spelling is the CG60 path — the receiver is the
// implicit `this`, so the capture would hold the receiver's ADDRESS (the
// frame's storage) rather than a copy of the value.
//
// RED on the base (r30-c1 @ 6ddec30b2): the `this.Size` row died with the
// SEGV; the bare `Size` row exited 70 with `Unhandled exception:
// System.MatchFailureException` — the case match over the clobbered tag of
// the dead frame.
BEZEL_TEST(choice_method_ref_receiver_9363,
           twin_spellings_inside_the_choice_spec_27_6) {
    auto r = runAotCheckedLenient(
        std::string("module M; import System; ") + kChoiceDecl +
        "  public method RefThis(): () -> int => this.Size; "
        "  public method RefBare(): () -> int => Size; "
        "end Shape; "
        "public class Program "
        "  private static method MakeA(): () -> int "
        "    var v := Shape.Named(\"hello\"); "
        "    return v.RefThis(); "
        "  end MakeA; "
        "  private static method MakeB(): () -> int "
        "    var v := Shape.Named(\"world\"); "
        "    return v.RefBare(); "
        "  end MakeB; "
        "  public static method Main() "
        "    var a := MakeA(); "
        "    var b := MakeB(); "
        "    Console.WriteLine(a()); "
        "    Console.WriteLine(b()); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "5\n5\n");
}

// The GENERIC BODY: a generic choice's instance method. One MethodSymbol
// serves every instantiation, so the thunk is emitted once and shared — the
// capture must still be the receiver's value.
//
// RED on the base (r30-c1 @ 6ddec30b2): the SEGV.
BEZEL_TEST(choice_method_ref_receiver_9363,
           generic_choice_receiver_spec_27_6) {
    auto r = runAotChecked(
        "module M; import System; "
        "public choice Res<T> Ok(v: T), Bad; "
        "  public method IsOk(): bool => "
        "    (case this of Ok(var v) => true, Bad => false); "
        "end Res; "
        "public class Program "
        "  private static method Make(): () -> bool "
        "    var v: Res<int> := Res<int>.Ok(7); "
        "    var f: () -> bool := v.IsOk; "
        "    return f; "
        "  end Make; "
        "  public static method Main() "
        "    var g := Make(); "
        "    Console.WriteLine(g()); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "True\n");
}

// The IMPORTED (xmod) form: the choice and its method come from another
// module, so the MethodSymbol is built by the module loader and the callee
// is an external symbol (`declare i32 @"bz$Lib.Shape$Size"(ptr)`).
//
// RED on the base (r30-c1 @ 6ddec30b2): the SEGV.
BEZEL_TEST(choice_method_ref_receiver_9363,
           imported_choice_receiver_spec_27_6) {
    const char kLib[] =
        "module Lib; import System; "
        "public choice Shape Circle(r: int), Named(n: int); "
        "  public method Size(): int => "
        "    (case this of Named(n) => n, Circle(r) => r); "
        "end Shape; ";
    const std::string app =
        "module App; import Lib; import System; "
        "public class Program "
        "  public static method Main() "
        "    var v: Lib.Shape := Lib.Shape.Named(1101); "
        "    var f: () -> int := v.Size; "
        "    Console.WriteLine(f()); "
        "  end Main; "
        "end Program; ";
    auto r = runAotModulesChecked({ModuleSource{"Lib", kLib},
                                   ModuleSource{"App", app}},
                                  "App");
    didNotCrash(r, 0, "1101\n");
    assertNoLeak(r);
}

// A choice with NO runtime-managed payload is leak-clean, so this row runs
// under the FULL memory net (AddressSanitizer over the generated module plus
// LeakSanitizer at exit) and asserts the leak count is zero: the capture is
// a COPY that outlives the forming frame, and it owns nothing it does not
// discharge.
//
// RED on the base (r30-c1 @ 6ddec30b2): the SEGV — the program never reached
// its `Console.WriteLine`.
BEZEL_TEST(choice_method_ref_receiver_9363,
           captured_choice_without_runtime_managed_payload_is_leak_clean_spec_27_6) {
    auto r = runAotChecked(
        "module M; import System; "
        "public choice Shape Circle(r: int), Named(n: int); "
        "  public method Size(): int => "
        "    (case this of Named(n) => n, Circle(r) => r); "
        "end Shape; "
        "public class Holder "
        "  public _g: (() -> int)? := null; "
        "  public method Via(v: Shape): int "
        "    _g := v.Size; "
        "    return 1; "
        "  end Via; "
        "  public method ReadG(): int => _g!(); "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      using var h := new Holder(); "
        "      do "
        "        var s := Shape.Named(i + 1000); "
        "        total := total + h.Via(s); "
        "      end; "
        "      total := total + h.ReadG(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "220100\n");
    assertNoLeak(r);
}

}  // namespace
