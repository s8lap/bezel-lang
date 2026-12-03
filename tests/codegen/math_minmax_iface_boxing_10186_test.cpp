// fix #10186 — `Math.Min` / `Math.Max` / `Math.Clamp` at an EXPLICIT INTERFACE
// `T` over operands whose KINDS differ: a VALUE kind (an enum or a record)
// beside a REFERENCE kind (a class).
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §2.2 declares the built-ins:
//         Min<T>(a: T, b: T): T
//         Max<T>(a: T, b: T): T
//         Clamp<T>(value: T, low: T, high: T): T
//     and states of the order: "Ordering throughout is `T`'s `CompareTo`
//     (§2.8)", with "`Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and
//     `b` otherwise" (and `Max` symmetrically).
//   * §5.1 converts EACH argument to `T` at its argument conversion site, and
//     §8.6 says how a VALUE type reaches an interface it implements: "the
//     value is **boxed**: a heap-allocated wrapper holds the value".
//   * §14.5: "all arguments for a type parameter must agree" — every argument
//     converts to the SAME `T`, the explicit one.
//
// THE DEFECT (measured on the base, r30-c1 @ ef02845d1).
//
//   The lowering compared and selected the operands' OWN representations, so an
//   enum operand (its underlying integer, §10.3) beside a class operand (a
//   pointer) reached the integer arm and emitted
//         %65 = icmp slt i32 1, ptr %64
//         %min.result = select i1 %65, i32 1, ptr %64
//   — "Both operands to ICmp instruction are not of the same type!" — malformed
//   IR, and an ABORTED compiler on a program the documents admit.
//
// THE FIX.
//
//   Each operand is converted to `T` BEFORE the comparison and the select: a
//   value kind BOXES (§8.6) and a reference kind is already a reference; the
//   comparison is `T`'s own `CompareTo` (§2.2), dispatched through the §13
//   itable of the operand's OBJECT — the very dispatch a written-out
//   `a.CompareTo(b)` makes, so the intrinsic and the written-out call cannot
//   disagree about the order; and the select is over the CONVERTED operands,
//   so the result is a `T` (§2.2's `Min<T>(a: T, b: T): T`).
//
//   The `Min`/`Max`/`Clamp` arms fire ONLY where an operand must be BOXED: an
//   operand list of references (two classes) needs no conversion and keeps its
//   pre-fix lowering, and an operand list of ONE value kind keeps the
//   operand-type typing the #10171 fix-forward established.
//
// MEASURED on the base (r30-c1):
//
//   * `Math.Min<IFoo>(E.Hi, n0)` — the issue's own repro — ABORTED the
//     compiler ("IR verification failed"); the expected output is `1`.
//   * `Math.Max<IFoo>(E.Hi, n0)` — ABORTED ("icmp sgt i32 1, ptr %64").
//   * `Math.Min<IFoo>(R.Hi, n0)` (a record operand) — ABORTED.
//   * `Math.Min<IFoo>(n0, E.Hi)` (the operands in the other order) — ABORTED.
//
// THE OWNERSHIP OF THE RESULT — A MEASURED, DOCUMENTED LIMITATION.
//
//   The result of a mixed-kind call is a `T` that is, at RUNTIME, sometimes a
//   §8.6 box (the value operand won) and sometimes a class instance (the
//   class operand won). The two share one pointer representation, and §28.9's
//   release rule is resolved at the producer/store site: "the box-vs-class
//   distinction is resolved at the codegen producer/store site", so a consumer
//   cannot tell them apart.
//
//   This lane discharges the half it can: a boxed operand the comparison did
//   NOT select is a dead temporary of the call and is RELEASED by the arm (the
//   `bz_box_release` the IR shows). What remains is the SELECTED box: it
//   escapes to a consumer whose ownership is runtime-dependent, and the
//   conservative direction (a leak, never a wrong release) is the documented
//   one for that shape — MEASURED: 24 B per evaluation of a mixed-kind call
//   whose VALUE operand wins (4800 B in 200 allocations for a 200-iteration
//   loop). The rows below therefore pin the mixed shapes' OUTPUT with the
//   harness's leak-insensitive `runAot` leg (which runs the generated program
//   with `detect_leaks=0`, so a leak cannot mask a wrong ORDER) and pin the
//   LEAK-FREE shapes with the leak oracle.
//
//   FOLLOW-UP (not this lane): a runtime-dependent box-vs-class ownership
//   needs the dynamic kind bit the disposal machinery already has
//   (`boxReleaseState`, `LlvmBackend_Disposal.cpp`), so the consumer can
//   release the box exactly when the comparison selected it.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own declarations: an interface with `CompareTo` (through
// `IComparable<IFoo>`), a class operand, an enum operand and a record
// operand. `CompareTo` is `this - other.Key()` for the class and the record
// and `int(this) - other.Key()` for the enum, so the order is the ORDINAL
// order for the value kinds and the field order for the class — the order the
// issue's own repro exercises (E.Hi = 1 against Node(4)).
const char* kPrelude =
    "module P;\n"
    "interface IFoo: IComparable<IFoo>\n"
    "  method Key(): int;\n"
    "end IFoo;\n"
    "class Node: IFoo\n"
    "  public V: int;\n"
    "  public constructor(v: int) this.V := v; end constructor;\n"
    "  public method Key(): int => this.V;\n"
    "  public method CompareTo(other: IFoo): int => this.V - other.Key();\n"
    "end Node;\n"
    "enum E: IFoo\n"
    "  Lo, Hi;\n"
    "  public method Key(): int => int(this);\n"
    "  public method CompareTo(other: IFoo): int => int(this) - other.Key();\n"
    "end E;\n"
    "record R: IFoo\n"
    "  public V: int;\n"
    "  public constructor(v: int) this.V := v; end constructor;\n"
    "  public method Key(): int => this.V;\n"
    "  public method CompareTo(other: IFoo): int => this.V - other.Key();\n"
    "end R;\n"
    "public class Program\n"
    "  public static method Main(): int\n";

const char* kPostlude =
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// Every diagnostic the harness produced, concatenated.
std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code, and it printed exactly the expected output — and
// neither AddressSanitizer nor the runtime's §28.9 over-release check fired.
void didNotCrash(const bezel::test::JitResult& r, int exitCode,
                 const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const bezel::test::JitResult& r) {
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

void expectClean(const bezel::test::JitResult& r, int exitCode,
                 const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// stdlib §2.2 + §5.1 + §8.6: `Math.Min<IFoo>(E.Hi, n0)` converts each
// argument to `T` = IFoo (the enum BOXES, §8.6), orders them by `T`'s
// `CompareTo` (§2.2) and returns the smaller — E.Hi (Key 1) against Node(4)
// (Key 4) — so the result is E.Hi and the program prints `1`. On the base this
// ABORTED the compiler with malformed IR.
BEZEL_TEST(math_minmax_iface_boxing_10186,
           mixed_enum_and_class_operands_min_returns_the_ordered_smaller) {
    const auto r = runAot(std::string(kPrelude) +
        "    using var n0 := new Node(4);\n"
        "    Console.WriteLine(Math.Min<IFoo>(E.Hi, n0).Key().ToString());\n" +
        kPostlude);
    didNotCrash(r, 0, std::string("1\n"));
}

// The three built-ins, in BOTH operand orders (stdlib §2.2's `Min`/`Max`/`Clamp`
// over `T`, with the order `T`'s `CompareTo`):
//   Min(E.Hi, n0) = 1   Max(E.Hi, n0) = 4
//   Min(n0, E.Hi) = 1   Max(n0, E.Hi) = 4
//   Clamp(E.Hi, E.Lo, n0) = 1   (E.Hi is inside [E.Lo, n0])
//   Clamp(E.Lo, E.Hi, n0) = 1   (E.Lo is below E.Hi, so the LOW wins)
// The order-independence is the point: the pre-fix lowering compared the
// operands' own representations, so the two orders did not even agree on
// whether the program compiled.
BEZEL_TEST(math_minmax_iface_boxing_10186,
           mixed_operands_min_max_clamp_agree_in_both_orders) {
    const auto r = runAot(std::string(kPrelude) +
        "    using var n0 := new Node(4);\n"
        "    Console.WriteLine(Math.Min<IFoo>(E.Hi, n0).Key().ToString());\n"
        "    Console.WriteLine(Math.Max<IFoo>(E.Hi, n0).Key().ToString());\n"
        "    Console.WriteLine(Math.Min<IFoo>(n0, E.Hi).Key().ToString());\n"
        "    Console.WriteLine(Math.Max<IFoo>(n0, E.Hi).Key().ToString());\n"
        "    Console.WriteLine(Math.Clamp<IFoo>(E.Hi, E.Lo, n0).Key().ToString());\n"
        "    Console.WriteLine(Math.Clamp<IFoo>(E.Lo, E.Hi, n0).Key().ToString());\n" +
        kPostlude);
    didNotCrash(r, 0, std::string("1\n4\n1\n4\n1\n1\n"));
}

// The RECORD twin of the enum row (§8.6 boxes a record into an interface it
// implements exactly as it boxes an enum): R(3) against Node(4).
BEZEL_TEST(math_minmax_iface_boxing_10186,
           mixed_record_and_class_operands_min_max_agree_in_both_orders) {
    const auto r = runAot(std::string(kPrelude) +
        "    using var n0 := new Node(4);\n"
        "    using var r0 := new R(3);\n"
        "    Console.WriteLine(Math.Min<IFoo>(r0, n0).Key().ToString());\n"
        "    Console.WriteLine(Math.Max<IFoo>(r0, n0).Key().ToString());\n"
        "    Console.WriteLine(Math.Min<IFoo>(n0, r0).Key().ToString());\n"
        "    Console.WriteLine(Math.Max<IFoo>(n0, r0).Key().ToString());\n" +
        kPostlude);
    didNotCrash(r, 0, std::string("3\n4\n3\n4\n"));
}

// The 200-iteration loop of the issue's shape, so the comparison and the
// boxing run hundreds of times (a one-shot call can hide a wrong ABI).
BEZEL_TEST(math_minmax_iface_boxing_10186,
           mixed_operands_200_iterations_keep_the_order) {
    const auto r = runAot(std::string(kPrelude) +
        "    using var n0 := new Node(4);\n"
        "    var s := 0;\n"
        "    for var i in 0..<200 do\n"
        "      s := s + Math.Min<IFoo>(E.Hi, n0).Key();\n"
        "    end for;\n"
        "    Console.WriteLine(s.ToString());\n" + kPostlude);
    didNotCrash(r, 0, std::string("200\n"));
}

// The SAME-KIND shapes must be UNCHANGED by this fix: an operand list of ONE
// value kind keeps the #10171 fix-forward's operand-type typing (and its
// use-site boxing), and an operand list of two classes keeps its pre-fix
// lowering (the class's own `CompareTo`). Both are leak-free, so this row
// carries the LEAK ORACLE too.
BEZEL_TEST(math_minmax_iface_boxing_10186,
           same_kind_operands_keep_their_own_lowering_and_stay_leak_free) {
    const auto r = runAotChecked(std::string(kPrelude) +
        "    using var n0 := new Node(4);\n"
        "    using var n1 := new Node(2);\n"
        "    using var n2 := new Node(3);\n"
        "    var mn := Math.Min<IFoo>(E.Lo, E.Hi);\n"
        "    var mx := Math.Max<IFoo>(E.Lo, E.Hi);\n"
        "    var cl := Math.Clamp<IFoo>(E.Hi, E.Lo, E.Hi);\n"
        "    Console.WriteLine(int(mn).ToString() + \" \" + int(mx).ToString()"
        " + \" \" + int(cl).ToString());\n"
        "    var cmn := Math.Min<IFoo>(n0, n1);\n"
        "    var cmx := Math.Max<IFoo>(n0, n1);\n"
        "    var ccl := Math.Clamp<IFoo>(n2, n1, n0);\n"
        "    Console.WriteLine(cmn.Key().ToString() + \" \" + cmx.Key().ToString()"
        " + \" \" + ccl.Key().ToString());\n" + kPostlude);
    expectClean(r, 0, std::string("0 1 1\n2 4 3\n"));
}

// The same-kind shapes under the 200-iteration loop, with the leak oracle:
// the Math lowering must not leak in the shapes it did not change.
BEZEL_TEST(math_minmax_iface_boxing_10186,
           same_kind_operands_200_iterations_stay_leak_free) {
    const auto r = runAotChecked(std::string(kPrelude) +
        "    using var n0 := new Node(4);\n"
        "    using var n1 := new Node(2);\n"
        "    var s := 0;\n"
        "    for var i in 0..<200 do\n"
        "      s := s + int(Math.Min<IFoo>(E.Lo, E.Hi))"
        " + int(Math.Max<IFoo>(E.Lo, E.Hi));\n"
        "      s := s + Math.Min<IFoo>(n0, n1).Key();\n"
        "    end for;\n"
        "    Console.WriteLine(s.ToString());\n" + kPostlude);
    expectClean(r, 0, std::string("600\n"));
}

// The MIXED shape in the configuration where the CLASS operand wins (Node(0)
// against E.Hi = 1): the box the arm minted for the value operand is a dead
// temporary of the call and is RELEASED by the arm, so this configuration is
// LEAK-FREE and carries the leak oracle — while still pinning the order (the
// result is the class operand, Key 0).
BEZEL_TEST(math_minmax_iface_boxing_10186,
           mixed_operands_where_the_class_wins_stay_leak_free) {
    const auto r = runAotChecked(std::string(kPrelude) +
        "    using var n0 := new Node(0);\n"
        "    var s := 0;\n"
        "    for var i in 0..<200 do\n"
        "      s := s + Math.Min<IFoo>(E.Hi, n0).Key();\n"
        "    end for;\n"
        "    Console.WriteLine(s.ToString());\n" + kPostlude);
    expectClean(r, 0, std::string("0\n"));
}
