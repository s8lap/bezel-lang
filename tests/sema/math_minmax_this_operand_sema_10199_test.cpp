// fix #10199 — the SEMA half of `Math.Min(this, other)` / `Math.Max(this,
// other)` / `Math.Clamp(this, lo, hi)`: the call's RESULT TYPE.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §2.2 (v0.361) declares
//         public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Max<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Clamp<T>(value: T, low: T, high: T): T
//           where T: IComparable<T>;
//     so the result is the OPERANDS' type, and §2.2 fixes the VALUE: `Min(a,
//     b)` is `a` when `a.CompareTo(b) <= 0`, else `b`; `Max(a, b)` is `a` when
//     `a.CompareTo(b) >= 0`, else `b`.
//   * spec §14.5 (v0.361) binds `T` by INFERENCE from the arguments, and
//     §12.3 gives `this` the ENCLOSING CLASS — so `Math.Min(this, other)` in
//     `class Node: IComparable<Node>` binds `T = Node`, and the result is a
//     `Node`.
//   * spec §14.1 (v0.361): inside a generic type's own declaration the current
//     instantiation is spelled with the type's own parameters — so in
//     `class C<U>: IComparable<C<U>>` the `this` operand is `C<U>` and the
//     result is `C<U>`.
//
// THE DEFECT. `ExprTC::typeCall`'s Math.Min/Max/Clamp class/record/enum/
// interface arm (src/sema/ExprTypecheck_Calls.cpp) derived the operand type
// from `ctx_.exprType` of the FIRST argument — and the resolver leaves the
// `this` / `base` spellings UNRESOLVED ("Slice 3b ... leave them
// unresolved"), so that read was NULL: the arm never ran, the CALL was left
// UNTYPED, and every use of it failed. `Math.Min(this, other).K` resolved no
// member at all (the receiver had no type to resolve against) and
// `var s := Math.Min(this, other); s.K` gave `s` no type either — so the
// whole expression degraded to a zero/null value behind the #2491 warning.
//
// MEASURED on the base (r30-c1 @ 66fa35765): the rows below print `0 0 0 0`
// where §2.2 requires `3 3 5 4`; the `var s := ...` spelling is refused
// outright by codegen's #2786 guard ("could not lower a comparison for this
// argument type").
//
// WHY THE ORACLE IS stdout AND NOT AN EXIT CODE. The subject is the VALUE
// stdlib §2.2 selects; a wrong value and the right value both exit 0.
//
// WHY EVERY ROW LOOPS 200 TIMES. CLAUDE.md, *Test and oracle rules*: "one-shot
// leak repros (loop 50–500×)". The loop runs the four selections 200×, so a
// leak or a use-after-free in the selection is not a one-shot accident the
// sanitizer can miss, and the row asserts LeakSanitizer counted nothing.
//
// WHY `runAotChecked` AND NOT `runAot`. The checked oracle compiles the
// generated code with AddressSanitizer, so the comparator dispatch's ABI (the
// `CompareTo` receiver and its one operand) is checked by the sanitizer, not
// merely observed through the printed value.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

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

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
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

}  // namespace

// ── THE ISSUE'S OWN REPRO, IN A PLAIN CLASS ─────────────────────────────────
// stdlib §2.2 + spec §14.5 + §12.3: `this` is the enclosing class, so `T` is
// `Node` and the result is a `Node` whose `.K` is the selected object's key.
// x.K = 3, y.K = 5 → Min = x (3), Max = y (5), Clamp(3, 4, 6) = lo (4).
BEZEL_TEST(math_minmax_this_operand_sema_10199,
           this_operand_types_the_call_as_the_enclosing_class_spec_14_5) {
    const JitResult r = runAotChecked(
        std::string(
            "module P;\n"
            "public class Node: IComparable<Node>\n"
            "  public K: int;\n"
            "  public constructor(k: int) this.K := k; end constructor;\n"
            "  public method CompareTo(other: Node): int => this.K - other.K;\n"
            "  public method MinK(other: Node): int => Math.Min(this, other).K;\n"
            "  public method MinLocalK(other: Node): int\n"
            "    var s := Math.Min(this, other);\n"
            "    return s.K;\n"
            "  end MinLocalK;\n"
            "  public method MaxK(other: Node): int => Math.Max(this, other).K;\n"
            "  public method ClampK(lo: Node, hi: Node): int => Math.Clamp(this, lo, hi).K;\n"
            "end Node;\n"
            "public class Program\n"
            "  public static method Main(): int\n"
            "    using var x := new Node(3);\n"
            "    using var y := new Node(5);\n"
            "    using var lo := new Node(4);\n"
            "    using var hi := new Node(6);\n"
            "    var acc := 0;\n"
            "    for var i in 0..<200 do\n"
            "      acc := acc + x.MinK(y) + x.MinLocalK(y) + x.MaxK(y) + "
            "x.ClampK(lo, hi);\n"
            "    end for;\n"
            "    Console.WriteLine(x.MinK(y).ToString() + \" \" + "
            "x.MinLocalK(y).ToString() + \" \" + x.MaxK(y).ToString() + \" \" + "
            "x.ClampK(lo, hi).ToString());\n"
            "    return 0;\n"
            "  end Main;\n"
            "end Program;\n"));
    expectClean(r, 0, std::string("3 3 5 4\n"));
}

// ── THE GENERIC-CLASS SHAPE ────────────────────────────────────────────────
// spec §14.1: inside `class C<U>` the current instantiation is `C<U>`, so the
// `this` operand is `C<U>` and the result is `C<U>` — the §12.9 walk must see
// `IComparable<C<U>>` reached AT `C<U>`.
BEZEL_TEST(math_minmax_this_operand_sema_10199,
           this_operand_types_the_call_as_the_generic_class_spec_14_1) {
    const JitResult r = runAotChecked(
        std::string(
            "module P;\n"
            "public class C<U>: IComparable<C<U>>\n"
            "  public K: int;\n"
            "  public constructor(k: int) this.K := k; end constructor;\n"
            "  public method CompareTo(other: C<U>): int => this.K - other.K;\n"
            "  public method MinK(other: C<U>): int => Math.Min(this, other).K;\n"
            "  public method MinLocalK(other: C<U>): int\n"
            "    var s := Math.Min(this, other);\n"
            "    return s.K;\n"
            "  end MinLocalK;\n"
            "  public method MaxK(other: C<U>): int => Math.Max(this, other).K;\n"
            "  public method ClampK(lo: C<U>, hi: C<U>): int => Math.Clamp(this, lo, hi).K;\n"
            "end C;\n"
            "public class Program\n"
            "  public static method Main(): int\n"
            "    using var x := new C<int>(3);\n"
            "    using var y := new C<int>(5);\n"
            "    using var lo := new C<int>(4);\n"
            "    using var hi := new C<int>(6);\n"
            "    var acc := 0;\n"
            "    for var i in 0..<200 do\n"
            "      acc := acc + x.MinK(y) + x.MinLocalK(y) + x.MaxK(y) + "
            "x.ClampK(lo, hi);\n"
            "    end for;\n"
            "    Console.WriteLine(x.MinK(y).ToString() + \" \" + "
            "x.MinLocalK(y).ToString() + \" \" + x.MaxK(y).ToString() + \" \" + "
            "x.ClampK(lo, hi).ToString());\n"
            "    return 0;\n"
            "  end Main;\n"
            "end Program;\n"));
    expectClean(r, 0, std::string("3 3 5 4\n"));
}
