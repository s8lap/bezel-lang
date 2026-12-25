// fix #8255 / #11318 (§25, §36.4, §36.5, §37.8, §9.7, §15.1, v0.377): the
// RESULT of a user-defined OPERATOR is never released, while the same body as
// a static METHOD is clean.
//
// THE DEFECT. §25: "Operators are declared as `public static` methods using
// the `operator` keyword." So `a - b` over a type that declares `operator -`
// CALLS a method — the operator's body is a declared-result position (§22.2),
// so it produces the result exactly as a method's `return` operand does
// (§21.7), and the caller owns that one reference and must release it
// (§37.8 *Runtime-managed types*, §36.4's *Producers* table).
//
// Before this fix, every rule that read "what does this expression's CALLEE
// produce?" read a CALL shape — `dynamic_cast<ast::CallExpr*>`, or
// `ctx.exprSymbol(*call->callee)` — and an operator use has NEITHER: it is a
// `BinaryExpr` / `UnaryExpr` whose resolved symbol is the operator's
// MethodSymbol, not a call's callee node. So an operator's result was
// classified by a DIFFERENT rule (or by no rule) than the same body written as
// a static method, and the reference the operator's body minted was never
// released.
//
// The ONE rule that answers it now lives in the SEMA layer
// (`sema::userOperatorSymbol` / `sema::calleeMethodSymbol`), because the
// question is "what did sema resolve?" and because the answer is needed BELOW
// codegen too (`common::isFreshOwnedClassProducer`, the shared
// ownership-facts core). Every site that asks it asks the same function.
//
// MEASURED on the base (dfeb43c72), generated-code ASan/LSan, 200
// evaluations per row:
//
//   row 1 (a `string` result)          7290 B in 400 allocations   (method twin clean)
//   row 2 (a `record` result — #8255)   7200 B in 400 allocations   (method twin clean)
//   row 3 (an inline `[N]string` result) 7290 B in 400 allocations   (method twin clean)
//   row 4 (an `owned` class result)      4800 B in 200 allocations   (method twin clean)
//   row 5 (an iterator result)           9552 B in 199 allocations   (method twin clean)
//   row 6 (an IMPORTED operator)         7200 B in 400 allocations   (method twin clean)
//
// ORACLE. The AOT family (`runAotChecked` / `runAotModulesChecked` — the
// shipping AOT path under the ASan/LSan net, never the deprecated in-process
// JIT harness). Every row asserts the program's own stdout and exit code, so
// a silent zero-fill cannot pass, and the leak rows assert the LEAK count (0
// allocations, 0 bytes) over the issue's own 200 iterations.
//
// FAIL-WITHOUT. Rows 1-6 are RED on the base: the program leaks (above), so
// the ASan/LSan leg fails them (`ran == false`) and the stdout assertion is
// never reached. Rows 7 and 8 are the suite's BOUNDARY CONTROLS (green on
// the base, by construction); each is red under a plausible wrong fix, named
// in the commit body.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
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
// and neither AddressSanitizer nor the runtime's §37.8 over-release check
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

// ROW 1 — a `string` result, the issue's own repro shape (§25 / §37.8,
// v0.377). The operator's body produces the returned string — a runtime-
// managed value whose memory is reclaimed automatically (§4.6) and which is
// held while referenced (§37.8's *Held while referenced*): the caller owns a
// reference of its own and must release it at scope end, or the value is
// never reclaimed.
//
// RED on the base (dfeb43c72): 7290 B in 400 allocations over the 200
// evaluations. The plain-method twin (`Bag.Sub(b, i)`) is clean.
BEZEL_TEST(operator_result_ownership_8255,
           operator_string_result_released_spec_37_8) {
    auto r = runAotChecked(
        "module M; import System; import System.Collections; "
        "public class Bag "
        "  public N: int; "
        "  public constructor(n: int) N := n; end constructor; "
        "  public static method operator -(a: Bag, n: int): string "
        "    => \"r\" + n.ToString(); "
        "end Bag; "
        "public class Program "
        "  static method Run(i: int): int "
        "    using var b := new Bag(i); "
        "    using var xs: Array<string> := [\"a\" + i.ToString(), "
        "                                     \"b\" + i.ToString()]; "
        "    var m := b - i; "
        "    return m.Length; "
        "  end Run; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do t := t + Run(i); end for; "
        "    Console.WriteLine($\"{t}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "690\n");
    assertNoLeak(r);
}

// ROW 2 — a `record` result whose component is a string: ISSUE #8255's own
// repro (§25 / §9.7 / §37.8, v0.377). The record's string field is minted by
// the operator's body (`new Tag(a.S + b.S)`), so the caller owns it and must
// release it at scope end — the scope-end `recordStringFields` disposal.
//
// RED on the base (dfeb43c72): 7200 B in 400 allocations over the 200
// evaluations (two allocations per evaluation: the fresh string and its
// bytes). The plain-method twin (`Tag.Join(a, b)`) is clean.
BEZEL_TEST(operator_result_ownership_8255,
           operator_record_result_released_spec_9_7) {
    auto r = runAotChecked(
        "module M; import System; "
        "public record Tag(S: string) "
        "  public static method operator +(a: Tag, b: Tag): Tag "
        "    => new Tag(a.S + b.S); "
        "end Tag; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do "
        "      var x := new Tag(\"x\"); "
        "      var u := x + new Tag(\"yy\"); "
        "      t := t + u.S.Length; "
        "    end; "
        "    Console.WriteLine($\"{t}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "600\n");
    assertNoLeak(r);
}

// ROW 3 — an INLINE ARRAY of strings as the result (§25 / §15.1 / §37.8,
// v0.377). The array's slots carry the runtime strings the operator minted;
// the caller owns them and must release them at scope end.
//
// The two reads are separated so the row cannot pass on a program whose array
// was never built: the first slot's length is the runtime string's
// ("r" + i, so 2 for i < 10, 3 for i < 100, 4 above), the second slot's is
// the literal "q" (1).
//
// RED on the base (dfeb43c72): 7290 B in 400 allocations over the 200
// evaluations (the runtime string in slot 0 — the literal in slot 1 is
// immortal). The plain-method twin (`Bag.Sub(b, i)`) is clean.
BEZEL_TEST(operator_result_ownership_8255,
           operator_inline_array_result_released_spec_15_1) {
    auto r = runAotChecked(
        "module M; import System; "
        "public class Bag "
        "  public N: int; "
        "  public constructor(n: int) N := n; end constructor; "
        "  public static method operator -(a: Bag, n: int): [2]string "
        "    => [\"r\" + n.ToString(), \"q\"]; "
        "end Bag; "
        "public class Program "
        "  static method Run(i: int): int "
        "    using var b := new Bag(i); "
        "    var x := b - i; "
        "    return x[0].Length + x[1].Length; "
        "  end Run; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do t := t + Run(i); end for; "
        "    Console.WriteLine($\"{t}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "890\n");
    assertNoLeak(r);
}

// ROW 4 — an `owned` CLASS result read as a receiver (§25 / §36.4 / §37.8,
// v0.377). §36.4's *Producers* table: a call to a method declared to return
// `owned T` transfers a fresh +1 the caller solely owns; §25 makes the
// operator such a method, so the operator's `owned` marker is read exactly as
// a method's is.
//
// RED on the base (dfeb43c72): 4800 B in 200 allocations over the 200
// evaluations (24 B per owned `Cell` object). The plain-method twin
// (`Bag.Sub(b, i)`) is clean.
BEZEL_TEST(operator_result_ownership_8255,
           operator_owned_class_result_disposed_spec_36_4) {
    auto r = runAotChecked(
        "module M; import System; "
        "public class Cell "
        "  public V: string; "
        "  public constructor(v: string) V := v; end constructor; "
        "end Cell; "
        "public class Bag "
        "  public N: int; "
        "  public constructor(n: int) N := n; end constructor; "
        "  public static method operator -(a: Bag, n: int): owned Cell "
        "    => new Cell(\"c\"); "
        "end Bag; "
        "public class Program "
        "  static method Run(i: int): int "
        "    using var b := new Bag(i); "
        "    return (b - i).V.Length; "
        "  end Run; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do t := t + Run(i); end for; "
        "    Console.WriteLine($\"{t}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}

// ROW 5 — an ITERATOR result (§25 / §36.5 / §29.3, v0.377). §36.5's
// announcement table, row 2 (mint-announcing, unmarked): every callee kind —
// calls mint; §29.3 *Iterator methods* is the family the head belongs to;
// §25 makes the operator such a call, so the frame is the caller's to
// dispose.
//
// RED on the base (dfeb43c72): 9552 B in 199 allocations over the 200
// evaluations (one state-machine frame per evaluation). The plain-method twin
// (`Bag.P(b, 5)`) is clean.
BEZEL_TEST(operator_result_ownership_8255,
           operator_iterator_result_disposed_spec_36_5) {
    auto r = runAotChecked(
        "module M; import System; import System.Collections.Generic; "
        "public record Bag(X: int) "
        "  public static method operator +(a: Bag, b: int): owned IEnumerable<int> "
        "    yield return 1; "
        "    yield return a.X; "
        "  end operator +; "
        "end Bag; "
        "public class Program "
        "  public static method Main(): int "
        "    var b := new Bag(1); "
        "    var n := 0; "
        "    for var i in 0..<200 do "
        "      using var q := b + 5; "
        "      for var v in q do n := n + v; end for; "
        "    end; "
        "    Console.WriteLine(n.ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "400\n");
    assertNoLeak(r);
}

// ROW 6 — an IMPORTED operator (§25 / §2.5 / §9.7 / §37.8, v0.377). The
// operator lives in ANOTHER module, so its body is not here to be walked: the
// import metadata answers instead (§2.5's wire return type), exactly as it
// answers for an imported static method.
//
// RED on the base (dfeb43c72): 7200 B in 400 allocations over the 200
// evaluations. The imported plain-method twin (`Lib.Tag.Join(a, b)`) is clean.
BEZEL_TEST(operator_result_ownership_8255,
           operator_imported_record_result_released_spec_2_5) {
    const std::vector<bezel::test::ModuleSource> mods = {
        {"Lib", R"BZL(module Lib;
public record Tag(S: string)
  public static method operator +(a: Tag, b: Tag): Tag => new Tag(a.S + b.S);
end Tag;
)BZL"},
        {"M", R"BZL(module M;
import System;
import Lib;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do
      var x := new Lib.Tag("x");
      var u := x + new Lib.Tag("yy");
      t := t + u.S.Length;
    end;
    Console.WriteLine($"{t}");
    return 0;
  end Main;
end Program;
)BZL"}};
    auto r = runAotModulesChecked(mods, "M");
    didNotCrash(r, 0, "600\n");
    assertNoLeak(r);
}

// ROW 7 — THE BOUNDARY CONTROL: an operator whose result is a BORROW the
// callee hands back — the field's own string (§25 / §37.8, v0.377).
//
// §25 makes the operator a `public static` method, so its body runs the SAME
// return mint a method's does: for a declared `string` return the mint either
// TRANSFERS an existing +1 or emits `emitStringRetain(v)` — the borrow case
// included. So the caller, which now reads the operator's declared result as
// a +1 producer, owns a reference of its OWN and its scope-end release is
// balanced; the FIELD keeps its own +1 and stays readable.
//
// The row is green on the base (the conservative verdict: the operator's
// result was read as a borrow, the caller retained on top of the field's +1
// and released only its own). It is RED under a plausible wrong fix — one
// that transfers the operator's result WITHOUT the callee's mint — because
// the scope-end release would then free the FIELD's string, and the read of
// `b.S` after that release is a heap-use-after-free in
// `bz$M.Bag$op$-$Bag_2c_int`'s caller.
//
// The inner `do ... end` block exists so the local's scope end (and its
// release) falls BETWEEN the operator's use and the field's later read.
BEZEL_TEST(operator_result_ownership_8255,
           boundary_operator_field_borrow_retained_spec_25) {
    auto r = runAotChecked(
        "module M; import System; "
        "public class Bag "
        "  public N: int; "
        "  public S: string := \"xy\"; "
        "  public constructor(n: int) N := n; end constructor; "
        "  public static method operator -(a: Bag, n: int): string => a.S; "
        "end Bag; "
        "public class Program "
        "  static method Run(i: int): int "
        "    using var b := new Bag(i); "
        "    var t := 0; "
        "    do "
        "      var m := b - i; "
        "      t := t + m.Length; "
        "    end; "
        "    return t + b.S.Length; "
        "  end Run; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do t := t + Run(i); end for; "
        "    Console.WriteLine($\"{t}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "800\n");
    assertNoLeak(r);
}

// ROW 8 — THE BOUNDARY CONTROL: the METHOD twin of row 1, byte-identical in
// body (§25, v0.377).
//
// §25's sentence is the WHOLE claim of this fix: an operator IS a method, so
// the two must agree. The row pins that the METHOD path is unchanged by the
// fix — the callee-side read of the declared return type now goes through the
// both-sources accessor (`sema::methodReturnResolvedType`) instead of a
// MethodDecl-only cast, and a wrong fix there would change what a plain
// method's `string` result is classified as (a borrow instead of a producer),
// which leaks the method's result on EVERY method call, not only on an
// operator's.
//
// Green on the base (the method path was already correct), and RED under that
// plausible wrong fix.
BEZEL_TEST(operator_result_ownership_8255,
           boundary_method_twin_result_released_spec_25) {
    auto r = runAotChecked(
        "module M; import System; import System.Collections; "
        "public class Bag "
        "  public N: int; "
        "  public constructor(n: int) N := n; end constructor; "
        "  public static method Sub(a: Bag, n: int): string "
        "    => \"r\" + n.ToString(); "
        "end Bag; "
        "public class Program "
        "  static method Run(i: int): int "
        "    using var b := new Bag(i); "
        "    using var xs: Array<string> := [\"a\" + i.ToString(), "
        "                                     \"b\" + i.ToString()]; "
        "    var m := Bag.Sub(b, i); "
        "    return m.Length; "
        "  end Run; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do t := t + Run(i); end for; "
        "    Console.WriteLine($\"{t}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "690\n");
    assertNoLeak(r);
}

}  // namespace
