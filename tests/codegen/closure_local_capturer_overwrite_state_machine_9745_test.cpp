// Codegen - #9745 / §27.5 + §28.9 + §29.7 (v0.360).
//
// THE ISSUE. #9736's escaping arm makes the first capture of a closure (or
// `string`) local `r` take a reference of its own when the capturing closure
// escapes (here: it is stored in a field) and can be overwritten while the
// frame still runs. That arm was declined in async and iterator bodies, whose
// locals live in a state-machine frame. So the first capture still handed
// `r`'s only reference to the closure's env, and overwriting the field
// disposed that env while the frame went on using `r`: a heap-use-after-free,
// freed by `bz_closure_release`.
//
// THE RULE. §27.5: a closure is a holder of each captured variable, and a
// captured variable lives as long as its declaring scope. §28.9: a
// runtime-managed reference is released once, when its last holder lets go.
// §29.7: an iterator abandoned at a yield (here by `break`) runs the cleanup
// of the scopes active at that yield, so the frame's own reference is given
// back on that path too.
//
// `runAotChecked` runs the program under ASan/LSan and stdout pins the
// values. Each shape still leaks a residue this issue is not about (named
// below), so the rows bound the leak by that residue instead of demanding
// zero. Every row fails on r30-c1.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

const char* kHolder =
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n";

// An ASYNC `Use(n, h): Task<int>`; Main sums `.Result` over 200 calls.
std::string asyncProgram(const std::string& useBody) {
    return std::string(kHolder) +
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
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// An ITERATOR `Gen(n, h): IEnumerable<int>`; Main sums every yielded value,
// leaving each enumeration after `take` values (0 drains it).
std::string iteratorProgram(const std::string& genBody, int take = 0) {
    std::string consume =
        take == 0
            ? std::string("        total := total + v;\n")
            : "        total := total + v;\n"
              "        c := c + 1;\n"
              "        if c = " + std::to_string(take) + " then\n"
              "          break;\n"
              "        end if;\n";
    return std::string(kHolder) +
        "public class Program\n"
        "  public static method Gen(n: int, h: Holder): IEnumerable<int>\n" +
        genBody +
        "  end Gen;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    for var j in 0 ..< 200 do\n"
        "      var c := 0;\n"
        "      for var v in Gen(j mod 4, h) do\n" +
        consume +
        "      end for;\n"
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
// `maxLeakBytes` leaked. LeakSanitizer stays ON, so a leak above the bound
// fails the row.
void expectNoUseAfterFree(const std::string& src, const std::string& out,
                          unsigned long long maxLeakBytes) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

// The residues these rows bound, none of them this issue's. CELL: the 8-byte
// capture cell of `r`, once per capture-cell allocation (#9741: the capturer
// reaches a field). The same programs without the second store to the field
// leak at least these bytes on r30-c1. STRING: the string twin's 7200 B in
// 400 allocations, which its overwrite-free twin leaks on r30-c1 too.
// ABANDON: 2400 B in 400 allocations, which r30-c1 leaks for the same
// iterator abandoned at its FIRST yield, before any overwrite.
constexpr unsigned long long kCell = 1600;
constexpr unsigned long long kString = 7200;
constexpr unsigned long long kAbandon = 2400;

}  // namespace

// The issue's async repro: the field holding the capturer is overwritten after an await. Expected sum 3200.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           issue_repro_async_field_capturer_overwritten_spec_27_5) {
    expectNoUseAfterFree(asyncProgram(
        "    var r := lambda() => n + 1;\n"
        "    h.F := lambda() => r() + 10;\n"
        "    var a := h.F();\n"
        "    var t := await Tick();\n"
        "    h.F := lambda() => n;\n"
        "    return r() + a + t;\n"), "3200\n", kCell);
}

// The issue's iterator repro: the field is overwritten between two yields. Expected sum 3000.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           issue_repro_iterator_field_capturer_overwritten_spec_27_5) {
    expectNoUseAfterFree(iteratorProgram(
        "    var r := lambda() => n + 1;\n"
        "    h.F := lambda() => r() + 10;\n"
        "    yield return h.F();\n"
        "    h.F := lambda() => n;\n"
        "    yield return r();\n"), "3000\n", kCell);
}

// The issue's async `string` repro. Expected sum 1200.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           issue_repro_async_string_capturer_overwritten_spec_28_9) {
    expectNoUseAfterFree(asyncProgram(
        "    var s := $\"a{n}\";\n"
        "    h.S := lambda() => s + \"x\";\n"
        "    var a := h.S().Length;\n"
        "    var t := await Tick();\n"
        "    h.S := lambda() => \"\";\n"
        "    return s.Length + a + t;\n"), "1200\n", kString);
}

// The iterator `string` twin. Expected sum 1000.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           iterator_string_capturer_overwritten_spec_28_9) {
    expectNoUseAfterFree(iteratorProgram(
        "    var s := $\"a{n}\";\n"
        "    h.S := lambda() => s + \"x\";\n"
        "    yield return h.S().Length;\n"
        "    h.S := lambda() => \"\";\n"
        "    yield return s.Length;\n"), "1000\n", kString);
}

// The capture and the overwrite sit in a loop with two yields per pass. Expected sum 3600.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           iterator_capture_and_overwrite_in_a_loop_spec_27_5) {
    expectNoUseAfterFree(iteratorProgram(
        "    var r := lambda() => n + 1;\n"
        "    for var k in 0 ..< 3 do\n"
        "      h.F := lambda() => r() + k;\n"
        "      yield return h.F();\n"
        "      h.F := lambda() => n;\n"
        "      yield return r();\n"
        "    end for;\n"), "3600\n", kCell);
}

// `r` itself is declared in the loop body, so each pass has its own frame reference. Expected sum 9000.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           iterator_captured_local_declared_in_a_loop_spec_28_9) {
    expectNoUseAfterFree(iteratorProgram(
        "    for var k in 0 ..< 3 do\n"
        "      var r := lambda() => n + k;\n"
        "      h.F := lambda() => r() + 10;\n"
        "      yield return h.F();\n"
        "      h.F := lambda() => n;\n"
        "      yield return r();\n"
        "    end for;\n"), "9000\n", 3 * kCell);
}

// The enumeration is abandoned after the overwrite, at the second yield: Dispose gives the frame's reference back (§29.7). Expected sum 3000.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           iterator_abandoned_after_overwrite_spec_29_7) {
    expectNoUseAfterFree(iteratorProgram(
        "    var r := lambda() => n + 1;\n"
        "    h.F := lambda() => r() + 10;\n"
        "    yield return h.F();\n"
        "    h.F := lambda() => n;\n"
        "    yield return r();\n"
        "    yield return r() + 100;\n", 2), "3000\n", kAbandon);
}

// The capture runs on one branch only (even n), before an await. Expected sum 1900.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           async_capture_on_one_branch_spec_28_9) {
    expectNoUseAfterFree(asyncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var a := 0;\n"
        "    if n mod 2 = 0 then\n"
        "      h.F := lambda() => r() + 10;\n"
        "      a := h.F();\n"
        "    end if;\n"
        "    var t := await Tick();\n"
        "    h.F := lambda() => n;\n"
        "    return r() + a + t;\n"), "1900\n", kCell / 2);
}

// Two awaits per loop pass, with `r` declared in the loop body. Expected sum 10200.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           async_two_awaits_per_loop_pass_spec_27_5) {
    expectNoUseAfterFree(asyncProgram(
        "    var x := 0;\n"
        "    for var k in 0 ..< 3 do\n"
        "      var r := lambda() => n + k;\n"
        "      h.F := lambda() => r() + 10;\n"
        "      x := x + await Tick();\n"
        "      x := x + h.F();\n"
        "      h.F := lambda() => n;\n"
        "      x := x + await Tick();\n"
        "      x := x + r();\n"
        "    end for;\n"
        "    return x;\n"), "10200\n", 3 * kCell);
}

// The body throws after the overwrite on n = 3; the unwind gives the frame's reference back. Expected sum 52250.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           async_throw_after_overwrite_spec_28_9) {
    expectNoUseAfterFree(
        std::string(kHolder) +
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static async method Use(n: int, h: Holder): Task<int>\n"
        "    var r := lambda() => n + 1;\n"
        "    h.F := lambda() => r() + 10;\n"
        "    var a := h.F();\n"
        "    var t := await Tick();\n"
        "    h.F := lambda() => n;\n"
        "    if n = 3 then\n"
        "      throw new InvalidOperationException(\"x\");\n"
        "    end if;\n"
        "    return r() + a + t;\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    for var j in 0 ..< 200 do\n"
        "      try\n"
        "        total := total + Use(j mod 4, h).Result;\n"
        "      catch\n"
        "        InvalidOperationException => do\n"
        "          total := total + 1000;\n"
        "        end\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n", "52250\n", kCell);
}

// An ASYNC LAMBDA body is a state-machine frame too. Expected sum 3200.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           async_lambda_field_capturer_overwritten_spec_27_5) {
    expectNoUseAfterFree(
        std::string(kHolder) +
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    var use := async lambda(n: int) => do\n"
        "      var r := lambda() => n + 1;\n"
        "      h.F := lambda() => r() + 10;\n"
        "      var a := h.F();\n"
        "      var t := await Tick();\n"
        "      h.F := lambda() => n;\n"
        "      return r() + a + t;\n"
        "    end;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + use(j mod 4).Result;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n", "3200\n", kCell);
}

// An ASYNC body whose capturer is overwritten by an `out` argument after an await: #9746 makes the `out` call an overwrite, and this fix gives the state-machine frame its own reference (§22.3). Expected sum 3200.
BEZEL_TEST(closure_local_capturer_overwrite_state_machine_9745,
           async_out_overwrite_after_await_spec_22_3) {
    expectNoUseAfterFree(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static method Mk(out f: () -> int)\n"
        "    f := lambda() => 9;\n"
        "  end Mk;\n"
        "  public static async method Use(n: int): Task<int>\n"
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 1;\n"
        "    var a := w();\n"
        "    var t := await Tick();\n"
        "    Program.Mk(out w);\n"
        "    return r() + w() + a + t;\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(j mod 4).Result;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n", "3200\n", kCell);
}
