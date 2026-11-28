// Codegen - #9736 / §27.5 + §28.9 (v0.360).
//
// THE ISSUE. A closure local `w` captures another closure (or `string`) local
// `r`. The FIRST capture took over the frame's only reference to `r`: the
// frame's own scope-end release was withheld, and the env's destructor gave
// that reference back. Reassigning `w` disposes the old closure, so its env
// released `r` while the frame still used it. ASan reported a
// heap-use-after-free on the 64-byte closure, freed by `bz_closure_release`.
//
// THE RULE. §27.5: a closure is a holder of each captured variable, and a
// captured variable lives as long as its declaring scope. §28.9: a
// runtime-managed reference is released once, when its last holder lets go.
// The capture therefore gives back only a reference it TOOK, and the frame
// keeps its own until the declaring scope ends.
//
// `runAotChecked` runs the program under ASan/LSan, so a use-after-free, a
// double release and a leak all flip `r.ran`; stdout pins the values. Every
// row except the two named controls fails on r30-c1.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

// A sync `Use(n): () -> int` with a `Holder` class carrying a function-typed
// field; Main calls it 200 times (n = 0..3 in turn) and sums the results.
std::string syncProgram(const std::string& useBody) {
    return
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int := lambda() => 0;\n"
        "end Holder;\n"
        "public class Program\n"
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

// An ASYNC `Use(n): Task<int>`; Main sums `.Result` over 200 calls.
std::string asyncProgram(const std::string& useBody) {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static async method Use(n: int): Task<int>\n" +
        useBody +
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(j mod 4).Result;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// An ITERATOR `Gen(n): IEnumerable<int>`; Main sums every yielded value.
std::string iteratorProgram(const std::string& genBody) {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Gen(n: int): IEnumerable<int>\n" +
        genBody +
        "  end Gen;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      for var v in Gen(j mod 4) do\n"
        "        total := total + v;\n"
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
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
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

void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    didNotCrash(r, 0, out);
    assertNoLeak(r);
}

// The shapes whose capture cell is not reclaimed (a capturer that reaches a
// field, one a second closure captures, one formed inside a loop): ASan with
// LeakSanitizer OFF. Each still leaks the 8-byte capture CELL once per call
// after the fix. That is a cell reclamation defect, not this issue's
// reference count: on r30-c1, the field and chain shapes with the later read
// of `r` removed (so the base run does not abort first) leak the same 8 bytes
// per call. The use-after-free and the over-release this issue is about abort
// the run under ASan either way, and stdout pins the values.
void expectNoUseAfterFree(const std::string& src, const std::string& out) {
    JitResult r = runAotCheckedLenient(src);
    didNotCrash(r, 0, out);
}

}  // namespace

// The issue's repro: `w` is reassigned and `r` is called after it. r() = n + 1, so the sum is 500.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           issue_repro_capturer_reassigned_then_r_called_spec_27_5) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    w := lambda() => n;\n"
        "    var x := r();\n"
        "    return lambda() => x;\n"), "500\n");
}

// `w` is reassigned on one branch only (even n). Expected sum 10900.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           capturer_reassigned_on_one_branch_spec_28_9) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    if n mod 2 = 0 then\n"
        "      w := lambda() => n;\n"
        "    end if;\n"
        "    var x := r() + w();\n"
        "    return lambda() => x;\n"), "10900\n");
}

// `w` is reassigned in a loop: the first pass disposes the capturer. Expected sum 1200.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           capturer_reassigned_in_a_loop_spec_28_9) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    for var i in 0 ..< 3 do\n"
        "      w := lambda() => n + i;\n"
        "    end for;\n"
        "    var x := r() + w();\n"
        "    return lambda() => x;\n"), "1200\n");
}

// Two capturers, both reassigned: each env gives back only what it took. Expected sum 1100.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           two_capturers_both_reassigned_spec_27_5) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    var v := lambda() => r() + 200;\n"
        "    w := lambda() => n;\n"
        "    v := lambda() => n;\n"
        "    var x := r() + v() + w();\n"
        "    return lambda() => x;\n"), "1100\n");
}

// The capture is made by a lambda NESTED in the reassigned capturer. Expected sum 21200.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           nested_lambda_in_reassigned_capturer_spec_27_5) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => (lambda() => r() + 1)() + 100;\n"
        "    var a := w();\n"
        "    w := lambda() => n;\n"
        "    var x := r() + a;\n"
        "    return lambda() => x;\n"), "21200\n");
}

// The `string` twin: the captured local is a concatenated string. Expected sum 900.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           string_local_capturer_reassigned_spec_28_9) {
    expectClean(syncProgram(
        "    var s := \"zz\" + n.ToString();\n"
        "    var w := lambda() => s.Length + 100;\n"
        "    w := lambda() => n;\n"
        "    var x := s.Length + w();\n"
        "    return lambda() => x;\n"), "900\n");
}

// An async frame: the capturer is reassigned between two awaits. Expected sum 900.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           async_capturer_reassigned_across_await_spec_27_5) {
    expectClean(asyncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    var t := await Tick();\n"
        "    w := lambda() => n;\n"
        "    var u := await Tick();\n"
        "    return r() + t + u;\n"), "900\n");
}

// The async `string` twin. Expected sum 800.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           async_string_capturer_reassigned_spec_28_9) {
    expectClean(asyncProgram(
        "    var s := \"zz\" + n.ToString();\n"
        "    var w := lambda() => s.Length + 100;\n"
        "    var t := await Tick();\n"
        "    w := lambda() => n;\n"
        "    return s.Length + t;\n"), "800\n");
}

// An iterator frame: the capturer is reassigned between two yields. Expected sum 21000.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           iterator_capturer_reassigned_between_yields_spec_27_5) {
    expectClean(iteratorProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    yield return w();\n"
        "    w := lambda() => n;\n"
        "    yield return r();\n"), "21000\n");
}

// The iterator `string` twin. Expected sum 21200.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           iterator_string_capturer_reassigned_spec_28_9) {
    expectClean(iteratorProgram(
        "    var s := \"zz\" + n.ToString();\n"
        "    var w := lambda() => s.Length + 100;\n"
        "    yield return w();\n"
        "    w := lambda() => n;\n"
        "    yield return s.Length;\n"), "21200\n");
}

// The capturer is stored straight into a field and the field is overwritten: an escaping env. Expected sum 21000.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           capturer_in_field_overwritten_spec_27_5) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var h := new Holder();\n"
        "    h.F := lambda() => r() + 100;\n"
        "    var a := h.F();\n"
        "    h.F := lambda() => n;\n"
        "    var x := r() + a;\n"
        "    return lambda() => x;\n"), "21000\n");
}

// A chain: `v` captures `w`, `w` captures `r`, and `w` is reassigned. Expected sum 21700.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           chain_capturer_of_capturer_reassigned_spec_28_9) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    var v := lambda() => w() + 1;\n"
        "    var a := v();\n"
        "    w := lambda() => n;\n"
        "    var x := r() + a + v();\n"
        "    return lambda() => x;\n"), "21700\n");
}

// The capturer is formed by an ASSIGNMENT inside a loop, so every pass forms a new env and disposes the previous one. Expected sum 1400.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           capturer_formed_by_assignment_in_a_loop_spec_28_9) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => 0;\n"
        "    for var i in 0 ..< 3 do\n"
        "      w := lambda() => r() + i;\n"
        "    end for;\n"
        "    var x := r() + w();\n"
        "    return lambda() => x;\n"), "1400\n");
}

// CONTROL (green on r30-c1): `return r;` after the capturer is reassigned. The return hands the caller the frame's reference (#4198). Expected sum 500.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           control_return_r_after_capturer_reassigned_spec_28_9) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    var a := w();\n"
        "    w := lambda() => 5;\n"
        "    return r;\n"), "500\n");
}

// CONTROL (green on r30-c1): the capturer dies at a nested block's end, the #3752 owner-scope release. Expected sum 21000.
BEZEL_TEST(closure_local_capturer_reassigned_9736,
           control_capturer_in_nested_block_spec_27_5) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var a := 0;\n"
        "    do\n"
        "      var w := lambda() => r() + 100;\n"
        "      a := w();\n"
        "    end;\n"
        "    var x := r() + a;\n"
        "    return lambda() => x;\n"), "21000\n");
}
