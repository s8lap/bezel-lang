// fix #9587 (§25 *Operator overloading*, §28.3 *Producers*, §28.9 *Runtime-
// managed types*, v0.360): a READ-ONLY user operator whose body applies ANOTHER
// user operator to its parameter is treated as ESCAPING, so the caller keeps
// the operand's payload alive — a leak.
//
// THE DEFECT. §25 declares an operator overload a `public static` METHOD ("An
// operator overload is declared as a `public static` method in the type that
// owns it"), so `a - b` at such an overload is a CALL: its operands are passed
// exactly like arguments to a method (§28.3), BY VALUE, and a by-value pass
// retains nothing (§9.7 / §35.4) — the callee's copy SHARES the caller's +1.
//
// The CALLEE-side analysis that decides whether a by-value parameter may
// outlive the call (`Emitter::isCalleeValueParamNonEscaping`, over
// `ValueParamEscapeWalker`) had two different rules for the same thing:
//
//   * a PLAIN CALL in the callee's body (`Sub(a, b)`) — the CallExpr arm asks
//     `argNonEscaping` → `valueArgToUserCallNonEscaping` → the very same
//     `isCalleeValueParamNonEscaping`, so a parameter handed to another local
//     method whose parameter provably does not outlive the call is ADMITTED;
//   * a USER-OPERATOR APPLICATION in the callee's body (`a - b`) — the
//     BinaryExpr arm walked both operands with the generic `expr()`, where a
//     bare parameter identifier is an ESCAPE.
//
// So the walk's operator-in-body arm was stricter than its call arm: the
// `+` operator's parameter was judged to escape, the `+` operator was judged to
// KEEP its operand, and the CALLER (`StringEscapeWalker::operatorOperandSafe`,
// #9368 — the caller-side rule that already reads an operator's operand as an
// ordinary call argument) kept the operand's payload alive at scope end. The
// plain-method twin of the same body (`public static method Sub/Add`) was clean.
//
// MEASURED on the base (r30-c1 @ d24a87262), 200 iterations, `bezelc
// --sanitize=address`: `transitive_op_ro` leaks 15200 B / 800 allocations; the
// plain-method twin `tw_transitive_ro` is clean (exit 0, no leak).
//
// THE FIX. The walk's operator arm now asks the ORDINARY call argument's
// question: an operand that is the tracked parameter is not an escape when the
// operator's own parameter at that position provably does not outlive the call
// (`userOperatorOperandNonEscaping` → `isCalleeValueParamNonEscaping`, the
// same callee-side analysis the plain call arm uses, and the same one the
// caller side uses for an operator operand). The gates are the plain call
// arm's: an imported operator, an operator declared on an INTERFACE
// (dispatched, §12.1), a generic operator and a non-plain parameter all answer
// "escapes" — the leak direction, never an early release.
//
// ORACLE. The AOT family (`runAotChecked` — the shipping AOT path under the
// ASan/LSan net, never the deprecated in-process JIT harness). Every row
// asserts the program's own stdout and exit code, so a silent zero-fill cannot
// pass, and the two leak rows assert the LEAK count (0 allocations, 0 bytes)
// over the issue's own 200 iterations, so the defect cannot hide under the
// sanitizer's noise.
//
// FAIL-WITHOUT. Rows 1, 2 and 4 are RED on the base: the program leaks 15200 B
// / 800 allocations (row 1), 15200 B / 800 allocations (row 2) and 7600 B / 400
// allocations (row 4) over the 200 iterations, so the ASan/LSan leg fails them
// (`ran == false`). Row 3 is the suite's BOUNDARY CONTROL — the ESCAPING-
// operator twin — and is green on the base (the conservative verdict is the
// leak direction, never an early release); it is RED under a plausible wrong
// fix that admits an operator whose body RETAINS its parameter.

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

// THE ISSUE'S REPRO (§25 / §28.3 / §28.9, v0.360), verbatim. A READ-ONLY
// `operator +` whose body applies ANOTHER read-only user operator (`-`) to its
// parameter; the two record locals are operands of the `+`.
//
// RED on the base (r30-c1 @ d24a87262): the two locals leak their payload at
// every use — 15200 B / 800 allocations over the 200 iterations — because the
// walk's operator-in-body arm called the `+` operator's parameter an escape.
// The plain-method twin of the same body (`public static method Sub/Add`) is
// clean on every arm.
BEZEL_TEST(operator_operand_transitive_escape_9587,
           transitive_operator_operand_released_spec_28_9) {
    auto r = runAotChecked(
        "module M; import System; import System.Collections.Generic; "
        "public record Tag(n: string) "
        "  public static method operator -(a: Tag, b: Tag): int "
        "    => a.n.Length - b.n.Length; "
        "  public static method operator +(a: Tag, b: Tag): int => (a - b) + 1; "
        "end Tag; "
        "public class Holder "
        "  public _f: Tag := new Tag(\"\"); "
        "  public method ReadF(): int => _f.n.Length; "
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
        "        var s := new Tag(\"p\" + (i + 1000).ToString()); "
        "        var t := new Tag(\"q\" + (i + 2000).ToString()); "
        "        total := total + (s + t); "
        "      end; "
        "      total := total + h.ReadF() + Store.ReadG(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}

// The TWO-LEVEL TRANSITIVE CHAIN (§25 / §28.3 / §28.9, v0.360): the `+`
// operator's body applies the `-` operator to its parameter, and the `-`
// operator's body applies the `*` operator to its parameter. Every level is a
// by-value call argument, so every level must be admitted for the caller's
// locals to be released at scope end.
//
// RED on the base (r30-c1 @ d24a87262): the same leak as row 1 — 15200 B /
// 800 allocations over the 200 iterations.
//
// The output is data-dependent on the operands' string lengths (5 + 5 = 10 per
// iteration, so 25 per iteration once the `+ 1` and `- 1` are counted), so the
// row cannot pass on a program whose operator chain was misread.
BEZEL_TEST(operator_operand_transitive_escape_9587,
           transitive_operator_chain_two_levels_released_spec_28_9) {
    auto r = runAotChecked(
        "module M; import System; import System.Collections.Generic; "
        "public record Tag(n: string) "
        "  public static method operator *(a: Tag, b: Tag): int "
        "    => a.n.Length * b.n.Length; "
        "  public static method operator -(a: Tag, b: Tag): int => (a * b) - 1; "
        "  public static method operator +(a: Tag, b: Tag): int => (a - b) + 1; "
        "end Tag; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      do "
        "        var s := new Tag(\"p\" + (i + 1000).ToString()); "
        "        var t := new Tag(\"q\" + (i + 2000).ToString()); "
        "        total := total + (s + t); "
        "      end; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "5000\n");
    assertNoLeak(r);
}

// The UNARY spelling of the same rule (§25.1: `+`, `-` and `~` are the
// overloadable unary operators; §28.3: the operand is a by-value call
// argument). A plain method's body applies a unary user operator to its
// parameter, so the operator's operand is that method's by-value parameter —
// the same shape the binary row above has, and the same verdict.
//
// RED on the base (r30-c1 @ d24a87262): the caller's local leaks its payload
// at every use — 7600 B / 400 allocations over the 200 iterations — because
// the walk's unary arm read the operand as an ESCAPE, so the callee-side
// analysis judged the method's parameter to escape.
BEZEL_TEST(operator_operand_transitive_escape_9587,
           unary_operator_operand_released_spec_28_9) {
    auto r = runAotChecked(
        "module M; import System; import System.Collections.Generic; "
        "public record Tag(n: string) "
        "  public static method operator -(a: Tag): int => a.n.Length; "
        "  public static method Measure(a: Tag): int => -a; "
        "end Tag; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      do "
        "        var s := new Tag(\"p\" + (i + 1000).ToString()); "
        "        total := total + Tag.Measure(s); "
        "      end; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// THE BOUNDARY CONTROL — the ESCAPING-operator twin: the `+` operator's body
// applies an operator that RETURNS its parameter. §25 lets an author-written
// body keep the operand (§28.9: a by-value pass retains nothing, so a body
// that returns the operand hands the caller a copy that names the caller's
// +1), and such an operator must STAY escaping: the caller keeps its own +1
// alive (the leak direction), and the caller's scope-end release must not
// free the payload the stored copy still names.
//
// It is green on the base (the conservative verdict), so it is the suite's
// BOUNDARY CONTROL: it pins that the operator arm the fix adds does NOT admit
// an operator that keeps its parameter, and it would go RED under a plausible
// wrong fix that admits it — `AddressSanitizer: heap-use-after-free` in
// `bz$M.Holder$ReadF`, the copy's read after the local's scope end.
//
// The row runs under the LENIENT oracle (no LSan): the caller keeping its +1
// alive IS the expected verdict here, so the payload leaks by design (7600 B /
// 400 allocations over the 200 iterations) — the same shape as the plain-method
// twin of the #9368 repro. The generated-code AddressSanitizer net
// (use-after-free, out-of-bounds) and the runtime's §28.9 over-release check
// stay ON, and the row asserts the program's own stdout and exit code.
BEZEL_TEST(operator_operand_transitive_escape_9587,
           boundary_twin_escaping_operator_kept_spec_25) {
    auto r = runAotCheckedLenient(
        "module M; import System; import System.Collections.Generic; "
        "public record Tag(n: string) "
        "  public static method operator -(a: Tag, b: Tag): Tag => a; "
        "  public static method operator +(a: Tag, b: Tag): Tag => (a - b); "
        "end Tag; "
        "public class Holder "
        "  public _f: Tag := new Tag(\"\"); "
        "  public method ReadF(): int => _f.n.Length; "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      using var h := new Holder(); "
        "      do "
        "        var s := new Tag(\"p\" + (i + 1000).ToString()); "
        "        var t := new Tag(\"q\" + (i + 2000).ToString()); "
        "        h._f := s + t; "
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
