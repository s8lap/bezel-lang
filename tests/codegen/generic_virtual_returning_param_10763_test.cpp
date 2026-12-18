// Regression test for issue #10763 — a block-bodied VIRTUAL generic method
// instantiated at `T = string`, RETURNING one of its parameters, was
// dispatched to the ERASED `T -> i32` template and segfaulted / over-released.
//
// THE DEFECT (§14.1 "Generic declarations" / §12 "Inheritance and Dispatch" /
// §12.1 "Members are non-virtual by default" / §28.9, v0.361).
//
// §14.1 makes an instantiation's member the CONSTRUCTED member: `Picker<string>`'s
// `Pick(a: T, b: T, c: bool): T` is `Pick(a: string, b: string, c: bool): string`.
// The vtable slot of `Picker<string>`'s OWN vtable (`vt$P.Picker.1$spec0`) still
// held the shared ERASED template `bz$P.Picker.1$Pick`, whose ABI is
// `(ptr, i32, i32, i1) -> i32` (T erased to the i32 placeholder), while the
// call site emitted the CONCRETE ABI `(ptr, ptr, ptr, i1) -> ptr`.
//
// MEASURED on the base (r30-c1) with `BEZEL_DUMP_IR=1` on the issue's own repro:
//
//   @"vt$P.Picker.1$spec0" = internal constant [7 x ptr] [... ptr @"bz$P.Picker.1$Pick"]
//   define i32 @"bz$P.Picker.1$Pick"(ptr %0, i32 %1, i32 %2, i1 %3)
//   ...
//   %102 = call ptr %101(ptr %76, ptr %77, ptr @.bz.str.74, i1 %98)
//
// The string handle reaches the template as an i32: the template returns the
// TRUNCATED handle, and the caller's `r.Length` faults on it —
// `SEGV on unknown address 0x000097af400f` under generated-code ASan.
//
// WHY IT SLIPPED. The virtual-dispatch branch asked #2019's LAYOUT-identity
// question (`instanceLayoutDiffersFromErasedTemplate(ms->parent)`): does the
// class's INSTANCE STORAGE move under the substitution? `Picker<T>` has no
// T-typed FIELD, so `%class.Picker` and `%class.Picker$spec0` are both
// `{ptr, i8}` — the layouts are IDENTICAL, the predicate is false, and the
// call fell through to "exactly today's path" (the fixed-ABI vtable slot).
// The question was the wrong one: the defect is in the BODY's ABI, not in the
// instance's layout (#4966's own note says it: "The defect is not in the
// LAYOUT — it is in the BODY. Layout-equal does not mean body-equal.").
//
// THE NON-VIRTUAL TWIN of the same body (`g1e`) was clean, and the reason is
// that it asks a DIFFERENT question at the same call site: "is the declaring
// class generic?" (`sema::genericParamCount(ms->parent) != 0`) — NOT "does the
// instance layout move?". The fix makes the virtual path ask the SAME question
// the non-virtual path asks, and route a firing to `emitVirtualGenericDispatch`
// (#580), which monomorphizes the body per (class, type-arg) through the SAME
// builder the non-virtual path uses (`buildSpecializedMethodFn`) — so the body
// AND its §28.9 retain/release convention match the non-virtual twin.
//
// ⚠ THE PREMISE OF EVERY ROW BELOW: the row must be RED on the base. The
// `T = int` and the interface-dispatch shapes are the base-green CONTROLS and
// live in the lane's `corpus-candidates/` directory, not here (a gtest row
// that is green on the base pins nothing).
//
// ORACLE. `runAotChecked` — the checked AOT path with AddressSanitizer over the
// GENERATED code and LeakSanitizer at exit. Every row asserts the program's own
// stdout AND its exit code AND that neither sanitizer fired, so a silent
// zero-fill cannot pass. Every row LOOPS 200 times inside the program (the
// §28.9 over-release and the leak are per-call, so a one-shot repro would hide
// under the sanitizer's noise).
//
// per §14.1, §12, §12.1, §28.9, §2.8.3 rule 4 (issue #10763)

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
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
// and neither AddressSanitizer nor LeakSanitizer fired. `runAotChecked`
// reports an abort and any sanitizer report as `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// ── The shape under test (§14.1 / §12.1) ────────────────────────────────────
//
// A GENERIC class with ONE block-bodied `virtual` method that takes two
// `T`-typed parameters and returns one of them. No `T`-typed FIELD — that is
// the whole point: the instance layout is IDENTICAL under every substitution,
// so the old layout-identity gate could not see the defect.
//
// The generic class is spelled ONCE per row (the type argument differs), so
// each row reads its own body.
const char* kPickerHead =
    "module P; "
    "import System; "
    "public class Picker<T> "
    "  public virtual method Pick(a: T, b: T, c: bool): T "
    "    if c then return a; end; "
    "    return b; "
    "  end Pick; "
    "end Picker; ";

// ── Row 1 (§14.1 / §28.9): THE ISSUE'S OWN REPRO — `T = string` ─────────────
//
// `x` is a HEAP string local (the issue's shape: a literal argument is
// clean, a heap string is not — the literal is a static address that
// survives the truncation, the heap handle does not). The method returns the
// parameter, so the caller's `r` is a reference to `x` (or to the literal
// `"zz"`), and the §28.9 over-release fires on the base as well as the
// SEGV.
//
// Expected: 200 iterations, even `i` returns `x` (length 9/10/11 by `i`),
// odd `i` returns `"zz"` (length 2) → 1045 + 200 = 1245.
BEZEL_TEST(codegen_generic_virtual_returning_param_10763,
           string_param_return_14_1_28_9) {
    expectClean(
        runAotChecked(
            std::string(kPickerHead) +
            "public class Program "
            "  public static method Main(): int "
            "    var acc := 0; "
            "    using var p := new Picker<string>(); "
            "    for var i in 0..<200 do "
            "      var x := i.ToString() + \"abcdefgh\"; "
            "      var r := p.Pick(x, \"zz\", i mod 2 = 0); "
            "      acc := acc + r.Length; "
            "    end for; "
            "    Console.WriteLine(acc); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        0, "1245\n");
}

// ── Row 2 (§14.1 / §28.9): the CLASS substitution ───────────────────────────
//
// `T` instantiated at a user CLASS type. The erased template's parameter is
// an i32 placeholder; the concrete one is a class POINTER — the same width
// mismatch as the string row, and the value read back proves WHICH parameter
// the method returned (7 for the first, 9 for the second), so a body that ran
// the wrong parameter cannot pass.
//
// Expected: 100 iterations return `t1` (v = 7) and 100 return `t2` (v = 9)
// → 100*7 + 100*9 = 1600.
BEZEL_TEST(codegen_generic_virtual_returning_param_10763,
           class_param_return_14_1_28_9) {
    expectClean(
        runAotChecked(
            "module P; "
            "import System; "
            "public class Thing "
            "  public v: int; "
            "  public constructor(x: int) this.v := x; end constructor; "
            "end Thing; "
            "public class Picker<T> "
            "  public virtual method Pick(a: T, b: T, c: bool): T "
            "    if c then return a; end; "
            "    return b; "
            "  end Pick; "
            "end Picker; "
            "public class Program "
            "  public static method Main(): int "
            "    var acc := 0; "
            "    using var p := new Picker<Thing>(); "
            "    for var i in 0..<200 do "
            "      using var t1 := new Thing(7); "
            "      using var t2 := new Thing(9); "
            "      var r := p.Pick(t1, t2, i mod 2 = 0); "
            "      acc := acc + r.v; "
            "    end for; "
            "    Console.WriteLine(acc); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        0, "1600\n");
}

// ── Row 3 (§14.1 / §28.9): the FUNCTION-TYPE substitution ───────────────────
//
// `T` instantiated at `() -> int`. The erased template's parameter is an i32
// placeholder; the concrete one is a CLOSURE POINTER. The returned closure is
// invoked, so the row reads the value the method handed back.
//
// Expected: 100 iterations return the first closure (7) and 100 the second
// (9) → 1600.
BEZEL_TEST(codegen_generic_virtual_returning_param_10763,
           fn_param_return_14_1_28_9) {
    expectClean(
        runAotChecked(
            std::string(kPickerHead) +
            "public class Program "
            "  public static method Main(): int "
            "    var acc := 0; "
            "    using var p := new Picker<() -> int>(); "
            "    for var i in 0..<200 do "
            "      var r := p.Pick(lambda() => 7, lambda() => 9, i mod 2 = 0); "
            "      acc := acc + r(); "
            "    end for; "
            "    Console.WriteLine(acc); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        0, "1600\n");
}

// ── Row 4 (§12 / §14.1): an OVERRIDE in a DERIVED GENERIC class ─────────────
//
// `SubPicker<T> : Picker<T>` overrides the virtual. The receiver is typed at
// the BASE (`var q: Picker<string> := p;`), so the call DYNAMICALLY dispatches
// to the derived override — the derived class is generic too, so the override
// is itself an erased template and the base-typed receiver must reach the
// derived class's PER-INSTANTIATION body.
//
// The override returns `a` — the HEAP string `x` — unconditionally. Two
// reasons, both measured:
//
//  * it proves the DERIVED body ran: the base's own body returns `x` for even
//    `i` and the literal `"zz"` for odd `i` (1245 in total), while the
//    derived's returns `x` every time (2090);
//  * it must be a HEAP string, not the `"zz"` literal: the erased template
//    returns its `T` parameter as an i32, and a literal's STATIC address
//    survives that truncation (the low 32 bits of a static address are the
//    address), so a literal argument hides the defect — the row would be
//    green on the base and would pin nothing. The heap string's handle does
//    not survive it (MEASURED on the base: the literal-shaped row exits 0
//    with 400; the heap-string-shaped row SEGVs).
//
// Expected: 200 iterations, each returning `x` — 9 characters for i < 10,
// 10 for i < 100, 11 above → 10*9 + 90*10 + 100*11 = 2090.
BEZEL_TEST(codegen_generic_virtual_returning_param_10763,
           derived_generic_override_12_14_1) {
    expectClean(
        runAotChecked(
            std::string(kPickerHead) +
            "public class SubPicker<T>: Picker<T> "
            "  public override method Pick(a: T, b: T, c: bool): T "
            "    return a; "
            "  end Pick; "
            "end SubPicker; "
            "public class Program "
            "  public static method Main(): int "
            "    var acc := 0; "
            "    using var p := new SubPicker<string>(); "
            "    var q: Picker<string> := p; "
            "    for var i in 0..<200 do "
            "      var x := i.ToString() + \"abcdefgh\"; "
            "      var r := q.Pick(x, \"zz\", i mod 2 = 0); "
            "      acc := acc + r.Length; "
            "    end for; "
            "    Console.WriteLine(acc); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        0, "2090\n");
}

}  // namespace
