// Codegen - #9712 / §28.9 + §27.5 + §28.3 (v0.360).
//
// THE ISSUE. A `string` local that a method returns BY NAME only under a branch
// leaked its value on every call that did not take the return: 5250 B / 300
// allocations per 200 calls of the issue's repro. The result was always right;
// the returning path was clean. It is the string twin of the closure leak #9674
// (and #9704) fixed.
//
// WHY. The escape walk reads a bare `return s;` as the way the local leaves the
// frame, so no scope-end release is armed for it and the return TRANSFERS the
// slot's reference to the caller. That is balanced only on the paths that reach
// the return; every other path out of the scope (the fall-through, an earlier
// return, the loop's next pass) left the reference in the slot with nothing to
// give it back. And the return lowering erased the slot's release entries from
// the whole scope stack, so the paths lowered AFTER it lost theirs too. §28.9:
// "every heap object is disposed exactly once"; §28.3 (a returned value is the
// caller's to dispose).
//
// THE FIX. A local whose ONLY way out of the frame is a bare `return s;` under
// a branch of its scope is made eligible for the ordinary scope-end release:
// that release fires on EVERY exit, and the return mints a reference of its own
// for the caller instead of transferring the slot's, so the returning path
// gives the slot's reference back exactly once (the walk's second pass, the
// return lowering's `retKeepsStringRelease`).
//
// `runAotChecked` runs the program under ASan/LSan, so a leak (the bug), a
// double release and a use-after-free (a result freed by the scope-end
// release) all flip `r.ran`; stdout pins the first call's returned string and
// the total length over 200 calls.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `Use(p, n): string` is the method under test; Main prints the result of the
// returning call `Use("abc", probeN)`, then sums the result lengths of 200 calls
// with `n = j mod 4`.
std::string program(const std::string& useBody, const std::string& probeN) {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Use(p: string, n: int): string\n" +
        useBody +
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", " + probeN + "));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 4).Length;\n"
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

}  // namespace

// The issue's repro: the local is returned when n = 1 and given up on the
// other three calls in four. Expected 700.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           issue_repro_return_under_one_branch_spec_28_9) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "1"), "k1\n700\n");
}

// The local is a COPY of the parameter (a borrow bound with its own
// reference): the same shape, the other eligibility set. Expected 822.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           borrow_copy_of_a_parameter_returned_under_a_branch_spec_28_9) {
    expectClean(program(
        "    var s := p;\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "1"), "abc\n822\n");
}

// The return sits two branches deep (the else arm of an `if`, itself under an
// `if`). Expected 650.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           return_in_the_nested_else_arm_spec_28_9) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    if n = 1 then\n"
        "      return \"one\";\n"
        "    else\n"
        "      if n = 2 then\n"
        "        return s;\n"
        "      end if;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "2"), "k2\n650\n");
}

// Two returns of the same local, each under its own branch: each returning
// path mints once and gives the slot's reference back once. Expected 600.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           two_conditional_returns_of_the_same_local_spec_28_3) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    if n = 2 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "2"), "k2\n600\n");
}

// The local is read into another string before the branch. Expected 550.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           local_read_and_returned_under_a_branch_spec_28_9) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    var m := s + \"!\";\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return m;\n",
        "1"), "k1\n550\n");
}

// The local is declared in a loop body and returned from it: a fresh binding
// per pass, each released once. Expected 800.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           return_inside_a_loop_body_spec_28_9) {
    expectClean(program(
        "    var res := \"none\";\n"
        "    for var k in 0 ..< 3 do\n"
        "      var s := \"k\" + (n + k).ToString();\n"
        "      if n + k = 2 then\n"
        "        return s;\n"
        "      end if;\n"
        "      res := res + s;\n"
        "    end for;\n"
        "    return res;\n",
        "1"), "k2\n800\n");
}

// The return leaves a `try` that has a `finally`. Expected 700.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           return_inside_a_try_with_a_finally_spec_28_9) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    try\n"
        "      if n = 1 then\n"
        "        return s;\n"
        "      end if;\n"
        "    finally\n"
        "      Console.Write(\"\");\n"
        "    end try;\n"
        "    return \"none\";\n",
        "1"), "k1\n700\n");
}

// The local is reassigned (its first value given up, its second returned).
// Expected 750.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           reassigned_then_returned_under_a_branch_spec_28_9) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    s := s + \"z\";\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "1"), "k1z\n750\n");
}

// An early `return` of something else, then a direct `return s;` of the
// declaring list: the early path never reaches the transfer (#9704's shape on
// the string side). Expected 550.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           earlier_exit_then_a_direct_return_spec_28_9) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    if n = 3 then\n"
        "      return \"three\";\n"
        "    end if;\n"
        "    return s;\n",
        "1"), "k1\n550\n");
}

// The local is also the element of an array literal on the path that does not
// return it (§28.11: the slot takes its own reference). Expected 1000.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           local_also_stored_in_an_array_literal_spec_28_11) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    var arr: Array<string> := [s];\n"
        "    return \"none\" + arr[0];\n",
        "1"), "k1\n1000\n");
}

// CONTROL (green on the base): the local is returned on every path, so the
// transfer was always balanced; the fix must not unbalance it. Expected 400.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           control_return_on_every_path_spec_28_3) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return s;\n",
        "1"), "k1\n400\n");
}

// A NULLABLE string local returned under a branch (§4.6: `string?` carries the
// same reference). Expected 100.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           nullable_string_local_returned_under_a_branch_spec_28_9) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Use(p: string, n: int): string?\n"
        "    var s: string? := \"k\" + n.ToString();\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return null;\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      var r := Use(\"pp\" + j.ToString(), j mod 4);\n"
        "      if r <> null then\n"
        "        total := total + r!.Length;\n"
        "      end if;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "100\n");
}

// A BLOCK-BODIED LAMBDA's own string local returned under a branch (the
// lambda is the function whose scope declares it). Expected 700.
BEZEL_TEST(string_local_returned_by_name_under_branch_9712,
           block_lambda_local_returned_under_a_branch_spec_28_9) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    var f := lambda(n: int): string => do\n"
        "      var s := \"k\" + n.ToString();\n"
        "      if n = 1 then\n"
        "        return s;\n"
        "      end if;\n"
        "      return \"none\";\n"
        "    end;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + f(j mod 4).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "700\n");
}
