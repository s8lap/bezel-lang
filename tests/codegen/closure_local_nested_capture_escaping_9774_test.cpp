// Codegen - #9774 / §27.5 + §28.9 (v0.360).
//
// THE ISSUE. A closure (or `string`) local `r` is captured FIRST by a lambda
// in a strictly deeper scope (a `do` block, an `if` / `else` arm, a loop body)
// or by a lambda passed as a call argument, and ALSO by a lambda that escapes
// (returned, stored in a field, added to an array). The first capture handed
// the frame's only reference to its env, and that env dies at the inner
// scope's end (or with the call statement), so `r` was freed while the
// escaping closure still called it: a heap-use-after-free on the 64-byte
// closure, freed by `bz_closure_release`. #3752 defers that release to the
// owner scope only when every capturer is non-escaping; the escaping capturer
// declined it.
//
// THE RULE. §27.5: a closure is a holder of each captured variable, and a
// captured variable lives as long as its declaring scope. §28.9: a
// runtime-managed reference is released once, when its last holder lets go.
// So the early env gives back only a reference it TOOK, and the frame keeps
// its own until the declaring scope ends.
//
// `runAotChecked` runs the program under ASan/LSan; stdout pins the values.
// Every row except the two named controls fails on r30-c1. Rows whose
// capturer reaches a field, an array or a state-machine frame still leak the
// 8-byte capture cell of `r` once per call (#9741, 1600 B over 200 calls),
// which the same programs with every capture in one scope leak on r30-c1
// too; those rows bound the leak by that residue instead of demanding zero.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

const char* kPrelude =
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "end Holder;\n";

// A sync `Use(n): () -> int`; Main calls it 200 times (n = 0..3 in turn) and
// sums what the returned closures give back.
std::string syncProgram(const std::string& useBody) {
    return std::string(kPrelude) +
        "public class Program\n"
        "  public static method Apply(f: () -> int): int\n"
        "    return f();\n"
        "  end Apply;\n"
        "  public static method Use(n: int): () -> int\n" +
        useBody +
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      var f := Use(j mod 4);\n"
        "      total := total + f();\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// An ASYNC `Use(n, h): Task<int>` whose escaping capturer is stored in `h.F`;
// Main sums `.Result` and `h.F()` over 200 calls.
std::string asyncProgram(const std::string& useBody) {
    return std::string(kPrelude) +
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static async method Use(n: int, h: Holder): Task<int>\n" +
        useBody +
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(j mod 4, h).Result;\n"
        "      total := total + h.F();\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// An ITERATOR `Gen(n, h): IEnumerable<int>`; Main sums every yielded value
// and `h.F()` over 200 calls.
std::string iteratorProgram(const std::string& genBody) {
    return std::string(kPrelude) +
        "public class Program\n"
        "  public static method Gen(n: int, h: Holder): IEnumerable<int>\n" +
        genBody +
        "  end Gen;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    for var j in 0 ..< 200 do\n"
        "      for var v in Gen(j mod 4, h) do\n"
        "        total := total + v;\n"
        "      end for;\n"
        "      total := total + h.F();\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer's byte count (0 when it printed no summary).
unsigned long long leakedBytes(const std::string& text) {
    unsigned long long bytes = 0, allocs = 0;
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs))
        return 0ull;
    std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
              << bytes << " byte(s) leaked\n";
    return bytes;
}

// No use-after-free, no over-release, the right values, and at most
// `maxLeakBytes` leaked (0: no LeakSanitizer report at all).
void expectSound(const std::string& src, const std::string& out,
                 unsigned long long maxLeakBytes) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    if (maxLeakBytes == 0) {
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") ==
                          std::string::npos);
    }
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

// #9741's capture-cell residue: 8 B per call, 200 calls.
constexpr unsigned long long kCell = 1600;

}  // namespace

// The issue's repro: `w` in a `do` block, the returned lambda after it. Expected 21000.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           issue_repro_do_block_then_returned_lambda_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    do\n"
        "      var w := lambda() => r() + 100;\n"
        "      x := w();\n"
        "    end;\n"
        "    return lambda() => x + r();\n"), "21000\n", 0);
}

// The issue's `if` spelling, taken only for n > 1. Expected 10850.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           if_arm_then_returned_lambda_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    if n > 1 then\n"
        "      var w := lambda() => r() + 100;\n"
        "      x := w();\n"
        "    end if;\n"
        "    return lambda() => x + r();\n"), "10850\n", 0);
}

// The `else` arm. Expected 21000.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           else_arm_then_returned_lambda_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    if n < 0 then\n"
        "      x := 5;\n"
        "    else\n"
        "      var w := lambda() => r() + 100;\n"
        "      x := w();\n"
        "    end if;\n"
        "    return lambda() => x + r();\n"), "21000\n", 0);
}

// A `for` body: the capture site runs twice, each env dies with its pass. Expected 21500.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           for_loop_body_then_returned_lambda_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    for var i in 0 ..< 2 do\n"
        "      var w := lambda() => r() + 50;\n"
        "      x := x + w();\n"
        "    end for;\n"
        "    return lambda() => x + r();\n"), "21500\n", 0);
}

// A `while` body. Expected 21000.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           while_loop_body_then_returned_lambda_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    var i := 0;\n"
        "    while i < 1 do\n"
        "      var w := lambda() => r() + 100;\n"
        "      x := w();\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return lambda() => x + r();\n"), "21000\n", 0);
}

// Two non-escaping lambdas in the block, and `r` called there too. Expected 21000.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           two_nested_non_escaping_lambdas_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    do\n"
        "      var w := lambda() => r() + 40;\n"
        "      var w2 := lambda() => r() + 60;\n"
        "      x := w() + w2() - r();\n"
        "    end;\n"
        "    return lambda() => x + r();\n"), "21000\n", 0);
}

// Two nested blocks deep. Expected 21000.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           two_blocks_deep_then_returned_lambda_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    do\n"
        "      do\n"
        "        var w := lambda() => r() + 100;\n"
        "        x := w();\n"
        "      end;\n"
        "    end;\n"
        "    return lambda() => x + r();\n"), "21000\n", 0);
}

// The non-escaping capturer is a call argument, a temporary of its statement. Expected 21000.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           argument_lambda_then_returned_lambda_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := Apply(lambda() => r() + 100);\n"
        "    return lambda() => x + r();\n"), "21000\n", 0);
}

// The argument lambda inside a `do` block. Expected 21000.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           argument_lambda_in_do_block_then_returned_lambda_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    do\n"
        "      x := Apply(lambda() => r() + 100);\n"
        "    end;\n"
        "    return lambda() => x + r();\n"), "21000\n", 0);
}

// `r` a `string` local. Expected 21200.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           string_local_do_block_then_returned_lambda_spec_28_9) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    do\n"
        "      var w := lambda() => s.Length + 100;\n"
        "      x := w();\n"
        "    end;\n"
        "    return lambda() => x + s.Length;\n"), "21200\n", 0);
}

// A `string` local captured in a loop body three times. Expected 3000.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           string_local_loop_body_then_returned_lambda_spec_28_9) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    for var i in 0 ..< 3 do\n"
        "      var w := lambda() => s.Length + i;\n"
        "      x := x + w();\n"
        "    end for;\n"
        "    return lambda() => x + s.Length;\n"), "3000\n", 0);
}

// The escaping capturer is stored to a field and the field returned. Expected 21000.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           escaping_capturer_stored_to_field_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    do\n"
        "      var w := lambda() => r() + 100;\n"
        "      x := w();\n"
        "    end;\n"
        "    var h := new Holder();\n"
        "    h.F := lambda() => x + r();\n"
        "    return h.F;\n"), "21000\n", kCell);
}

// Capturers added to an array from a loop body: each pass's env holds `r`. Expected 2600.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           loop_capturers_added_to_array_spec_28_9) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var fs := new Array<() -> int>();\n"
        "    for var i in 0 ..< 3 do\n"
        "      fs.Add(lambda() => r() + i);\n"
        "    end for;\n"
        "    var x := 0;\n"
        "    for var f in fs do\n"
        "      x := x + f();\n"
        "    end for;\n"
        "    return lambda() => x + r();\n"), "2600\n", kCell);
}

// An escaping capturer returned from inside the `if` arm that also holds `w`. Expected 10850.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           returned_from_the_nested_arm_spec_28_9) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    if n > 1 then\n"
        "      var w := lambda() => r() + 100;\n"
        "      x := w();\n"
        "      return lambda() => x + r();\n"
        "    end if;\n"
        "    return lambda() => r();\n"), "10850\n", kCell);
}

// An async body: the escaping capturer goes to a field after an await. Expected 221700.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           async_do_block_then_field_capturer_spec_27_5) {
    expectSound(asyncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    do\n"
        "      var w := lambda() => r() + 100;\n"
        "      x := w();\n"
        "    end;\n"
        "    var t := await Tick();\n"
        "    h.F := lambda() => r() + 1000;\n"
        "    return x + r() + t;\n"), "221700\n", kCell);
}

// An iterator body: the escaping capturer goes to a field between yields. Expected 221500.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           iterator_do_block_then_field_capturer_spec_27_5) {
    expectSound(iteratorProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    do\n"
        "      var w := lambda() => r() + 100;\n"
        "      x := w();\n"
        "    end;\n"
        "    yield return x;\n"
        "    h.F := lambda() => r() + 1000;\n"
        "    yield return r();\n"), "221500\n", kCell);
}

// CONTROL (clean on r30-c1): `w` in the method's own scope. Expected 21000.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           control_same_scope_capture_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    var w := lambda() => r() + 100;\n"
        "    x := w();\n"
        "    return lambda() => x + r();\n"), "21000\n", 0);
}

// CONTROL (clean on r30-c1): only non-escaping capturers, so #3752 defers. Expected 21000.
BEZEL_TEST(closure_local_nested_capture_escaping_9774,
           control_nested_capture_without_escaping_capturer_spec_27_5) {
    expectSound(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    do\n"
        "      var w := lambda() => r() + 100;\n"
        "      x := w();\n"
        "    end;\n"
        "    var y := x + r();\n"
        "    return lambda() => y;\n"), "21000\n", 0);
}
