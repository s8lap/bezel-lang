// Codegen - #9824 / §27.5 + §28.9 (v0.360).
//
// THE ISSUE. A `string` local whose FIRST capture sits in a scope that does
// not run on some calls (a `for` body that runs zero times, a `while` false at
// entry, an `if` / `else` / `case` arm not taken, a call-argument lambda in
// such a loop) and which an ESCAPING lambda (returned, or stored in a field)
// also captures leaked on every call that skipped the capture site: the
// frame's reference and, with it, the string and its data (36 B per call for
// `"ab" + n.ToString()`).
//
// THE RULE. §27.5: a closure is a holder of each captured variable, and a
// captured variable lives as long as its declaring scope. §28.9: a
// runtime-managed reference is released once, when its last holder lets go.
// The escaping capturer's env took its own reference; the frame's reference
// is the declaring scope's to give back on EVERY path out, whether or not the
// capture site ran (#9774 kept it in an entry slot written AT the capture
// site, so a path that skipped the site reached the exit with an empty slot).
//
// `runAotChecked` runs the program under ASan/LSan: no leak, no
// use-after-free, no over-release; stdout pins the values. Every row except
// the two named controls fails on r30-c1.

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

// A sync `Use(n): () -> int`; Main calls it 200 times with `arg` and sums what
// the returned closures give back.
std::string syncProgram(const std::string& useBody, const std::string& arg) {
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
        "      var f := Use(" + arg + ");\n"
        "      total := total + f();\n"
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

// No use-after-free, no over-release, no leak, and the right values.
void expectSound(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// The issue's repro: `Use(0)` on every call, so the loop never runs. Expected 600.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           issue_repro_for_body_runs_zero_times_spec_27_5) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    for var i in 0 ..< n do\n"
        "      var w := lambda() => s.Length + i;\n"
        "      x := x + w();\n"
        "    end for;\n"
        "    return lambda() => x + s.Length;\n", "0"), "600\n");
}

// The same body with n = 0, 1, 0, 1 ...: the one-iteration path must stay clean. Expected 900.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           for_body_skipped_on_half_the_calls_spec_27_5) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    for var i in 0 ..< n do\n"
        "      var w := lambda() => s.Length + i;\n"
        "      x := x + w();\n"
        "    end for;\n"
        "    return lambda() => x + s.Length;\n", "j mod 2"), "900\n");
}

// A `while` whose condition is false at entry. Expected 900.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           while_false_at_entry_spec_27_5) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    var k := 0;\n"
        "    while k < n do\n"
        "      var w := lambda() => s.Length + k;\n"
        "      x := x + w();\n"
        "      k := k + 1;\n"
        "    end while;\n"
        "    return lambda() => x + s.Length;\n", "j mod 2"), "900\n");
}

// An `if` arm holding the first capture, not taken for n = 0. Expected 1000.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           if_arm_not_taken_spec_27_5) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    if n > 0 then\n"
        "      var w := lambda() => s.Length + n;\n"
        "      x := x + w();\n"
        "    end if;\n"
        "    return lambda() => x + s.Length;\n", "j mod 2"), "1000\n");
}

// The `else` arm holding the first capture, not taken for n = 0. Expected 1500.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           else_arm_not_taken_spec_27_5) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    if n = 0 then\n"
        "      x := 5;\n"
        "    else\n"
        "      var w := lambda() => s.Length + n;\n"
        "      x := x + w();\n"
        "    end if;\n"
        "    return lambda() => x + s.Length;\n", "j mod 2"), "1500\n");
}

// A `case` arm holding the first capture, not taken for n = 0. Expected 1700.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           case_arm_not_taken_spec_27_5) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    case n of\n"
        "      1 => do\n"
        "        var w := lambda() => s.Length + n;\n"
        "        x := x + w();\n"
        "      end,\n"
        "      _ => x := 7\n"
        "    end case;\n"
        "    return lambda() => x + s.Length;\n", "j mod 2"), "1700\n");
}

// The first capture is a call-argument lambda in the skipped loop. Expected 900.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           argument_lambda_in_skipped_loop_spec_27_5) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    for var i in 0 ..< n do\n"
        "      x := x + Apply(lambda() => s.Length + i);\n"
        "    end for;\n"
        "    return lambda() => x + s.Length;\n", "j mod 2"), "900\n");
}

// The escaping capturer is stored into a field and returned from it. Expected 900.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           escaping_capturer_stored_to_field_spec_27_5) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    var h := new Holder();\n"
        "    for var i in 0 ..< n do\n"
        "      var w := lambda() => s.Length + i;\n"
        "      x := x + w();\n"
        "    end for;\n"
        "    h.F := lambda() => x + s.Length;\n"
        "    return h.F;\n", "j mod 2"), "900\n");
}

// `break` before the capture site on some calls (n = 0..3). Expected 1700.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           break_before_the_capture_site_spec_27_5) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    for var i in 0 ..< 3 do\n"
        "      if i = n then break; end if;\n"
        "      var w := lambda() => s.Length + i;\n"
        "      x := x + w();\n"
        "    end for;\n"
        "    return lambda() => x + s.Length;\n", "j mod 4"), "1700\n");
}

// A `return` inside the loop before the capture site (n = 0..3). Expected 16200.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           return_before_the_capture_site_in_loop_spec_27_5) {
    expectSound(syncProgram(
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    for var i in 0 ..< 3 do\n"
        "      if i = n then return lambda() => 100 + s.Length; end if;\n"
        "      var w := lambda() => s.Length + i;\n"
        "      x := x + w();\n"
        "    end for;\n"
        "    return lambda() => x + s.Length;\n", "j mod 4"), "16200\n");
}

// The string is declared in a loop body, so its scope re-enters, and a `continue` skips the field store. Expected 1200.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           declared_in_a_loop_body_with_continue_spec_27_5) {
    expectSound(syncProgram(
        "    var h := new Holder();\n"
        "    var acc := 0;\n"
        "    for var k in 0 ..< 3 do\n"
        "      var s := \"q\" + (n + k).ToString();\n"
        "      var x := 0;\n"
        "      for var i in 0 ..< n do\n"
        "        var w := lambda() => s.Length + i;\n"
        "        x := x + w();\n"
        "      end for;\n"
        "      if k = 1 then continue; end if;\n"
        "      h.F := lambda() => x + s.Length;\n"
        "      acc := acc + h.F();\n"
        "    end for;\n"
        "    return lambda() => acc;\n", "j mod 2"), "1200\n");
}

// CONTROL (clean on r30-c1; the ASan leg is what a corpus case cannot
// express): an ASYNC body keeps the frame's reference in its pre-boxing frame
// field, so the zero-iteration path was already released. A fix that moved
// the declaration-time store into a state-machine frame would double-release
// here. Expected 2000.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           control_async_body_loop_runs_zero_times_spec_27_5) {
    expectSound(std::string(kPrelude) +
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static async method Use(n: int, h: Holder): Task<int>\n"
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    for var i in 0 ..< n do\n"
        "      var w := lambda() => s.Length + i;\n"
        "      x := x + w() + await Tick();\n"
        "    end for;\n"
        "    h.F := lambda() => x + s.Length;\n"
        "    return x + s.Length;\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(j mod 2, h).Result;\n"
        "      total := total + h.F();\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n", "2000\n");
}

// CONTROL (clean on r30-c1): the iterator twin. Expected 1800.
BEZEL_TEST(string_local_skipped_first_capture_escaping_9824,
           control_iterator_body_loop_runs_zero_times_spec_27_5) {
    expectSound(std::string(kPrelude) +
        "public class Program\n"
        "  public static method Gen(n: int, h: Holder): IEnumerable<int>\n"
        "    var s := \"ab\" + n.ToString();\n"
        "    var x := 0;\n"
        "    for var i in 0 ..< n do\n"
        "      var w := lambda() => s.Length + i;\n"
        "      x := x + w();\n"
        "      yield return x;\n"
        "    end for;\n"
        "    h.F := lambda() => x + s.Length;\n"
        "    yield return s.Length;\n"
        "  end Gen;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    for var j in 0 ..< 200 do\n"
        "      for var v in Gen(j mod 2, h) do\n"
        "        total := total + v;\n"
        "      end for;\n"
        "      total := total + h.F();\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n", "1800\n");
}
