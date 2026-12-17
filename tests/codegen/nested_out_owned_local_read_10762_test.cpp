// Codegen — issue #10762: a local read early in a full expression is freed
// when a LATER nested call overwrites the local through `ref` / `out`.
//
// THE DEFECT. §22.5 *Evaluation order* (v0.362): "A call's supplied argument
// expressions are evaluated in call-site textual order", so in
// `Use(s, Fill(out s, i))` the read of `s` happens BEFORE the nested call
// runs, and §7.4 (v0.362) has "an `out` argument store[] at its copy-out on
// normal return ... after the callee's code has run" — `Fill`'s, before
// `Use` is entered. The store releases the value it displaces, so `Use`
// read a freed string: a heap-use-after-free (MEASURED, ASan, every row
// below, on r30-c1). §28.9 (v0.362): a string's or function value's
// "lifetime is managed by the runtime without user involvement", so the
// program must see the value it read.
//
// THE FIX (rule P1 of the #9543 design note, at the READ). §7.4 *Stable
// locals* (v0.362): a stable local "is not named by a `ref` or `out` argument
// in the region". A read of a local the full expression names by `ref`/`out`
// therefore takes a reference of its own at the read, released at the full
// expression's end (and on the unwind edge).
//
// THE ROWS (oracle: `runAotChecked`, ASan + LSan; 200 iterations each). Every
// row is RED on r30-c1 (heap-use-after-free) and GREEN, leak-free, with the
// fix. The base-green controls (the same-call twin, a later argument with no
// `ref`/`out`, an `out` naming another local, the captured local written by
// a callee) are not rows: they are corpus candidates in the lane's probe
// directory.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program compiled, ran to exit 0, printed `out`, and neither ASan nor
// LSan reported anything.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// The loop every row runs: `s` a fresh string local, `f` a fresh function
// local, re-bound each iteration; `body` is one statement that reads one of
// them and, later in the same full expression, overwrites it by `ref`/`out`.
std::string prog(const std::string& body) {
    return "module P;\n"
           "import System;\n"
           "public class Program\n"
           "  static method Fill(out x: string, i: int): int\n"
           "    x := i.ToString() + \"zz\";\n"
           "    return 1;\n"
           "  end Fill;\n"
           "  static method Bump(ref x: string, i: int): int\n"
           "    x := i.ToString() + \"yy\";\n"
           "    return 1;\n"
           "  end Bump;\n"
           "  static method Same(out x: string, i: int): int\n"
           "    x := i.ToString() + \"ABCDEFGHIJKLMNOPQRSTUVWXYZ\";\n"
           "    return 1;\n"
           "  end Same;\n"
           "  static method FillF(out x: () -> int, i: int): int\n"
           "    x := lambda() => i + 1;\n"
           "    return 1;\n"
           "  end FillF;\n"
           "  static method Id(n: int): int => n;\n"
           "  static method Wrap(n: int): int => n + 1;\n"
           "  static method Use(a: string, n: int): int => a.Length + n;\n"
           "  static method Use3(a: string, n: int, m: int): int => "
           "a.Length + n + m;\n"
           "  static method UseF(a: () -> int, n: int): int => a() + n;\n"
           "  public static method Main(): int\n"
           "    var acc := 0;\n"
           "    for var i in 0..<200 do\n"
           "      var s := i.ToString() + \"abcdefghijklmnopqrstuvwxyz\";\n"
           "      var f: () -> int := lambda() => i * 2;\n"
           "      " + body + "\n"
           "    end;\n"
           "    Console.WriteLine(acc);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// Sum over i in 0..<200 of the length of `s` before the overwrite: the digits
// of 0..199 (490) plus 26 per iteration.
constexpr int kLenSum = 490 + 26 * 200;  // 5690

}  // namespace

// The issue's repro, verbatim: `out` in a nested call of a later argument.
BEZEL_TEST(codegen_nested_out_owned_local_read_10762,
           issue_10762_nested_out_string) {
    const char* kIssue = R"BZL(module P;
import System;
public class Program
  static method Fill(out x: string, i: int): int
    x := i.ToString() + "zz";
    return 1;
  end Fill;
  static method Use(a: string, n: int): int => a.Length + n;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var s := i.ToString() + "abcdefghijklmnopqrstuvwxyz";
      acc := acc + Use(s, Fill(out s, i));
    end;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(kIssue), std::to_string(kLenSum + 200) + "\n");
}

// The `ref` spelling of the same displacement.
BEZEL_TEST(codegen_nested_out_owned_local_read_10762,
           nested_ref_string) {
    expectClean(runAotChecked(prog("acc := acc + Use(s, Bump(ref s, i));")),
                std::to_string(kLenSum + 200) + "\n");
}

// Three levels down, in the third argument of three.
BEZEL_TEST(codegen_nested_out_owned_local_read_10762,
           nested_out_depth_three_third_argument) {
    expectClean(
        runAotChecked(prog(
            "acc := acc + Use3(s, Id(i), Wrap(Wrap(Fill(out s, i))));")),
        std::to_string(kLenSum + 19900 + 600) + "\n");
}

// A function value read, displaced by a nested `out`: the callee invokes the
// value it was handed (the old lambda, `i * 2`).
BEZEL_TEST(codegen_nested_out_owned_local_read_10762,
           nested_out_function_value) {
    expectClean(
        runAotChecked(prog("acc := acc + UseF(f, FillF(out f, i));")),
        std::to_string(2 * 19900 + 200) + "\n");
}

// The call goes through a FUNCTION VALUE, not a method, and the displaced
// argument is itself a function value. (The `string` argument of the same
// call, `g(s, Fill(out s, i))`, is already clean on the base: #5281's pin in
// the function-value call's argument loop retains it as it is evaluated.)
BEZEL_TEST(codegen_nested_out_owned_local_read_10762,
           call_through_function_value) {
    expectClean(
        runAotChecked(prog("var g := lambda(a: () -> int, n: int) => "
                           "a() + n; acc := acc + g(f, FillF(out f, i));")),
        std::to_string(2 * 19900 + 200) + "\n");
}

// The read is a BINARY operand, not an argument. The spec states no operand
// order for `+` (§17.1's table gives associativity only), so `Same` writes a
// string of the displaced one's length and the printed value is the same under
// either order. The compiler reads the left operand first, so the right
// operand's nested `out` displaces the string the left read is lending.
BEZEL_TEST(codegen_nested_out_owned_local_read_10762,
           binary_operand) {
    expectClean(
        runAotChecked(prog(
            "acc := acc + (s + Same(out s, i).ToString()).Length;")),
        std::to_string(kLenSum + 200) + "\n");
}
