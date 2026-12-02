// Regression tests for issue #10108 — `Math.Clamp` with `low` greater than
// `high` must raise `ArgumentException`.
//
// THE GOVERNING TEXT. stdlib §2.2 (v0.361), the DECLARATION's own
// annotation and the "Raises." paragraph that follows it:
//
//     public static method Clamp<T>(value: T, low: T, high: T): T where T: IComparable<T>;
//         // low > high: ArgumentException
//
//   **Raises.** `Clamp` raises `ArgumentException` when `low` compares
//   greater than `high`, and `DivRem` raises `DivideByZeroException` when `b`
//   is `0`. Non-throwing form: none for either — a precondition.
//
// and, in the same section, the sentence that makes the raise a PRECONDITION
// rather than a fourth result:
//
//   `Clamp(value, low, high)` returns `low` when `value` compares less than
//   `low`, `high` when it compares greater than `high`, and `value` otherwise.
//   Those three results answer the call only where `low` does not compare
//   greater than `high`: where it does (`low.CompareTo(high) > 0`), the call
//   raises `ArgumentException` whatever `value` is, as the declaration's
//   annotation states.
//
// THE DEFECT. The `Math.Clamp` lowering in
// `src/codegen/LlvmBackend_Calls.cpp` (`Emitter::tryLowerBuiltinClassCall`,
// the `Clamp` arm) computed the result and returned it, with NO check of
// `low` against `high` at all — the guard §2.2 requires was simply not
// there. So a call whose `low` compares greater than `high` answered with a
// VALUE where the documents require a raise.
//
// MEASURED on the base (`r30-c1`): the issue's own integer call
// `Math.Clamp(5, 9, 1)` printed `9` and exited 0; the class-typed call
// printed `9` and exited 0; `Math.Clamp(5.0, 9.0, 1.0)` printed `9` and
// exited 0. None of them raised.
//
// THE CONFORMANCE CORPUS ALREADY SAID SO. The rule corpus case
// `tests/conformance/rules/cases/l2_2_0002.bzl` ("Clamp raises
// ArgumentException when low exceeds high") expects the program to print
// `threw`, and its banked baseline row recorded the case as a KNOWN
// DIVERGENCE (`fail`): the corpus was right and the compiler was wrong. This
// commit banks that case as `pass`.
//
// WHY THE ORACLE IS stdout AND THE EXIT CODE. The raise is a runtime fault:
// caught, it prints the handler's own text; uncaught, the runtime reports it
// and exits 70 (EX_SOFTWARE, §33.3 / §31.4). The uncaught rows therefore
// pin the exit code and an EMPTY stdout, and the caught row pins the
// handler's text.
//
// WHY THE CLASS ROW RUNS UNDER ASan. The class-typed call is the one that
// exercises the whole exception path: the raise allocates the exception
// object, the throw edge unwinds the enclosing scopes' disposals, the
// handler catches it, and the caught object is released. The
// `runAotChecked` oracle compiles the generated code with AddressSanitizer
// and LeakSanitizer, so a double-free or a leak on that path is caught.
//
// WHY EVERY ROW LOOPS 200 TIMES WHERE IT CAN. The class row runs the raise
// 200× so the raise/catch/dispose path is exercised hundreds of times under
// the sanitizer — a one-shot raise can hide a wrong ABI or a leak the
// sanitizer's noise would otherwise hide (CLAUDE.md, *Test and oracle
// rules*: "one-shot leak repros (loop 50–500×)"). The UNCAUGHT rows cannot
// loop: the first raise ends the program (that is the point of those rows).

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

// The program ran, exited with the program's own exit code, printed exactly
// the expected text, and neither AddressSanitizer nor the runtime's §28.9
// over-release check fired.
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    std::string text = r.stdoutText;
    if (!text.empty() && text.back() == '\n') text.pop_back();
    BEZEL_EXPECT_EQ(text, out);
    const std::string diag = diagnosticText(r);
    BEZEL_EXPECT_TRUE(diag.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(diag.find("refcount over-release") == std::string::npos);
}

// The issue's CLASS-TYPED shape, VERBATIM from #10108's repro: a class that
// implements `IComparable<Item>` and declares the member, so the call is
// ADMITTED and ordered by §2.2's "Ordering throughout is `T`'s `CompareTo`".
// The issue's own repro spells the class over a GENERIC base (`B<T>`), and
// that shape is REFUSED at compile time on the base (#2786: the inherited
// `CompareTo` is not reachable) — that is the #10008 / #10019 admission work,
// which is out of scope here. The shape below is the same class path over a
// class that declares its own `CompareTo`, which the base ADMITS and lowers.
const char* kItemClass =
    "module M;\n"
    "import System;\n"
    "public class Item: IComparable<Item>\n"
    "  public K: int;\n"
    "  public constructor(k: int) this.K := k; end constructor;\n"
    "  public method CompareTo(other: Item): int => this.K - other.K;\n"
    "end Item;\n";

// The class call, with the raise CAUGHT: the handler prints the exception's
// own type name, which is what §2.2's raise must deliver to a handler.
const char* kClassCallCaught =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var v := new Item(5);\n"
    "    using var lo := new Item(9);\n"
    "    using var hi := new Item(1);\n"
    "    try\n"
    "      Console.WriteLine(Math.Clamp(v, lo, hi).K.ToString());\n"
    "    catch\n"
    "      ArgumentException => Console.WriteLine(\"ArgumentException\"),\n"
    "    end try;\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The SAME class call, 200×, with the raise caught and COUNTED: the raise
// happens whatever `value` is (§2.2), so every iteration must raise.
const char* kClassCallLoop200 =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var caught := 0;\n"
    "    for var i in 0..<200 do\n"
    "      using var v := new Item(5);\n"
    "      using var lo := new Item(9);\n"
    "      using var hi := new Item(1);\n"
    "      try\n"
    "        Console.WriteLine(Math.Clamp(v, lo, hi).K.ToString());\n"
    "      catch\n"
    "        ArgumentException => caught := caught + 1;\n"
    "      end try;\n"
    "    end for;\n"
    "    Console.WriteLine(caught.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A plain program whose body is the given statements.
std::string prog(const std::string& body) {
    return "module M;\n"
           "import System;\n"
           "public class Program\n"
           "  public static method Main(): int\n" + body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ── ROW 1 — the issue's own INTEGER call, UNCAUGHT ─────────────────────────
// stdlib §2.2: "`Clamp` raises `ArgumentException` when `low` compares
// greater than `high`". `low` is 9 and `high` is 1, so the call raises; with
// no handler the runtime reports it and exits 70 (§33.3).
//
// Pre-fix: printed `9` and exited 0.
BEZEL_TEST(math_clamp_low_gt_high_raise_10108,
           the_int_arm_raises_an_uncaught_argument_exception) {
    const JitResult r = runAot(
        prog("    Console.WriteLine(Math.Clamp(5, 9, 1).ToString());\n"));
    expectRan(r, 70, "");
}

// ── ROW 2 — the DOUBLE call, UNCAUGHT ─────────────────────────────────────
// The same raise on the floating arm of the same call.
//
// Pre-fix: printed `9` and exited 0.
BEZEL_TEST(math_clamp_low_gt_high_raise_10108,
           the_double_arm_raises_an_uncaught_argument_exception) {
    const JitResult r = runAot(
        prog("    Console.WriteLine(Math.Clamp(5.0, 9.0, 1.0).ToString());\n"));
    expectRan(r, 70, "");
}

// ── ROW 3 — the UNSIGNED arm, UNCAUGHT ─────────────────────────────────────
// The unsigned comparison is the point of this row: `low` is 4294967295u and
// `high` is 1u, so `low` compares GREATER than `high` by T's own (unsigned)
// order. A SIGNED comparison of the same two words would read 4294967295u
// as -1 and answer "not greater", which is the wrong reading of an unsigned
// T (§2.2 / §5.1) — so this row is what pins the signedness.
//
// Pre-fix: printed `1` and exited 0.
BEZEL_TEST(math_clamp_low_gt_high_raise_10108,
           the_unsigned_arm_raises_an_uncaught_argument_exception) {
    const JitResult r = runAot(
        prog("    Console.WriteLine(Math.Clamp(0u, 4294967295u, 1u).ToString());\n"));
    expectRan(r, 70, "");
}

// ── ROW 4 — the CLASS-typed call, CAUGHT ───────────────────────────────────
// The `IComparable` class path: the raise is a runtime fault a handler can
// catch, and the handler prints the exception's type name.
//
// Pre-fix: printed `9` (the class-typed call returned a value) and exited 0.
BEZEL_TEST(math_clamp_low_gt_high_raise_10108,
           the_class_arm_raises_an_argument_exception_the_handler_catches) {
    const JitResult r = runAotChecked(std::string(kItemClass) + kClassCallCaught);
    expectRan(r, 0, "ArgumentException");
    assertNoLeak(r);
}

// ── ROW 5 — the CLASS-typed call, 200×, under the sanitizer ─────────────────
// The raise happens WHATEVER `value` is (§2.2), so all 200 iterations raise;
// the row pins the count, and the sanitizer pins that the raise/catch/dispose
// path leaks nothing and frees nothing twice.
//
// Pre-fix: the count was `0` (no raise at all).
BEZEL_TEST(math_clamp_low_gt_high_raise_10108,
           the_class_arm_raises_every_time_without_leaking) {
    const JitResult r = runAotChecked(std::string(kItemClass) + kClassCallLoop200);
    expectRan(r, 0, "200");
    assertNoLeak(r);
}
