// Codegen - #9727 / §28.9 + §27.5 + §28.3 (v0.360).
//
// THE ISSUE. A `string` local that a non-escaping lambda captures AND the body
// returns BY NAME under a branch leaked its value on every call that did not
// take the return (6729 B / 350 allocations per 200 calls of the issue's
// repro). #4198 made the capture's envdtor stop releasing such a local (the
// return's silent transfer and the envdtor's release both claim the frame's one
// reference), which leaves a path that does NOT return it with nobody to give
// the reference back. #9712 fixed the uncaptured twin and left this shape.
//
// THE FIX. Such a local (never written; every capturing lambda non-escaping,
// `cellFreeEligible_`) keeps its one reference to the owner scope's deferred
// content release (`capturedCellContentRelease`), which now fires on EVERY exit
// of the scope, and each `return` of it mints the caller's reference. The
// returning path gives the slot's reference back once and hands the caller one
// of its own; every other path gives it back once. §28.9: "every heap object is
// disposed exactly once"; §27.5 (a non-escaping closure's captures die with the
// owner scope); §28.3 (a return hands the caller a reference).
//
// `runAotChecked` runs each program under ASan/LSan, so a leak (the bug), a
// double release and a use-after-free all flip `r.ran`; stdout pins the first
// call's result and the total length over 200 calls.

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

// The issue's repro shape: the lambda is formed in the `n > 5` branch, the local
// is returned when n = 3. Expected stdout "abcx\n836\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           issue_repro_lambda_in_one_branch_returned_in_another_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Apply(g: () -> int): int\n"
        "    return g();\n"
        "  end Apply;\n"
        "  public static method Use(p: string, n: int): string\n"
        "    var t := p + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      if f() > 100 then return t; end if;\n"
        "    end if;\n"
        "    if n = 3 then return t; end if;\n"
        "    return \"none\";\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx\n836\n");
}

// The lambda is formed in the local's OWN scope, before the conditional return. Expected stdout "abcx\n1011\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           lambda_in_the_owner_scope_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Apply(g: () -> int): int\n"
        "    return g();\n"
        "  end Apply;\n"
        "  public static method Use(p: string, n: int): string\n"
        "    var t := p + \"x\";\n"
        "    var f := lambda() => t.Length;\n"
        "    if n = 3 then return t; end if;\n"
        "    return \"none\" + f().ToString();\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx\n1011\n");
}

// Two lambdas capture the local; the return is conditional. Expected stdout "abcx\n1177\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           two_lambdas_capture_the_local_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Apply(g: () -> int): int\n"
        "    return g();\n"
        "  end Apply;\n"
        "  public static method Use(p: string, n: int): string\n"
        "    var t := p + \"x\";\n"
        "    var f := lambda() => t.Length;\n"
        "    var g := lambda() => t.Length + 1;\n"
        "    if n = 3 then return t; end if;\n"
        "    return \"none\" + (f() + g()).ToString();\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx\n1177\n");
}

// The capturing lambda is an argument of a call (non-escaping), not a local. Expected stdout "abcx\n1011\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           lambda_passed_as_an_argument_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Apply(g: () -> int): int\n"
        "    return g();\n"
        "  end Apply;\n"
        "  public static method Use(p: string, n: int): string\n"
        "    var t := p + \"x\";\n"
        "    var k := Apply(lambda() => t.Length);\n"
        "    if n = 3 then return t; end if;\n"
        "    return \"none\" + k.ToString();\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx\n1011\n");
}

// The conditional return is lowered BEFORE the capture site. Expected stdout "abcx\n1011\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           return_before_the_lambda_is_formed_spec_28_9) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Apply(g: () -> int): int\n"
        "    return g();\n"
        "  end Apply;\n"
        "  public static method Use(p: string, n: int): string\n"
        "    var t := p + \"x\";\n"
        "    if n = 3 then return t; end if;\n"
        "    var f := lambda() => t.Length;\n"
        "    return \"none\" + f().ToString();\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx\n1011\n");
}

// Two returns of the local, each under its own branch, lambda in a branch. Expected stdout "abcx\n1023\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           two_conditional_returns_spec_28_3) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Apply(g: () -> int): int\n"
        "    return g();\n"
        "  end Apply;\n"
        "  public static method Use(p: string, n: int): string\n"
        "    var t := p + \"x\";\n"
        "    var k := 0;\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      k := f();\n"
        "    end if;\n"
        "    if n = 3 then return t; end if;\n"
        "    if n = 4 then return t; end if;\n"
        "    return \"none\" + k.ToString();\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 4));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx\n1023\n");
}

// The local is a COPY of the parameter (a borrow bound with its own reference). Expected stdout "abc\n986\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           borrow_copy_of_a_parameter_spec_28_9) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Apply(g: () -> int): int\n"
        "    return g();\n"
        "  end Apply;\n"
        "  public static method Use(p: string, n: int): string\n"
        "    var t := p;\n"
        "    var f := lambda() => t.Length;\n"
        "    if n = 3 then return t; end if;\n"
        "    return \"none\" + f().ToString();\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abc\n986\n");
}

// The return sits in a `try` with a `finally`. Expected stdout "abcx\n1011\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           return_inside_try_finally_spec_31_2) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Apply(g: () -> int): int\n"
        "    return g();\n"
        "  end Apply;\n"
        "  public static method Use(p: string, n: int): string\n"
        "    var t := p + \"x\";\n"
        "    var f := lambda() => t.Length;\n"
        "    var k := 0;\n"
        "    try\n"
        "      if n = 3 then return t; end if;\n"
        "    finally\n"
        "      k := f();\n"
        "    end try;\n"
        "    return \"none\" + k.ToString();\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx\n1011\n");
}

// The lambda is formed in a loop body; the return is inside the loop. Expected stdout "abcx\n1186\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           lambda_in_a_loop_body_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Apply(g: () -> int): int\n"
        "    return g();\n"
        "  end Apply;\n"
        "  public static method Use(p: string, n: int): string\n"
        "    var t := p + \"x\";\n"
        "    var k := 0;\n"
        "    for var i in 0 ..< 3 do\n"
        "      var f := lambda() => t.Length + i;\n"
        "      k := k + f();\n"
        "      if i = 1 and n = 3 then return t; end if;\n"
        "    end for;\n"
        "    return \"none\" + k.ToString();\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx\n1186\n");
}

// The lambda is formed in a deeper `do` block of the local's scope. Expected stdout "abcx\n836\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           lambda_in_a_do_block_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Apply(g: () -> int): int\n"
        "    return g();\n"
        "  end Apply;\n"
        "  public static method Use(p: string, n: int): string\n"
        "    var t := p + \"x\";\n"
        "    do\n"
        "      var f := lambda() => t.Length;\n"
        "      if f() > 3 and n = 3 then return t; end if;\n"
        "    end;\n"
        "    return \"none\";\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx\n836\n");
}

// An ASYNC method: an `await` between the capture and the conditional return. Expected stdout "abcx\n1011\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           async_method_with_an_await_between_spec_30_1) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static async method Use(p: string, n: int): Task<string>\n"
        "    var t := p + \"x\";\n"
        "    var f := lambda() => t.Length;\n"
        "    var w := await Tick();\n"
        "    if n = 3 then return t; end if;\n"
        "    return \"none\" + f().ToString();\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3).Result);\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Result.Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx\n1011\n");
}

// An ASYNC method, the issue's shape: lambda in one branch, `await` in it. Expected stdout "abcx\n836\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           async_method_lambda_in_one_branch_spec_30_1) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static async method Use(p: string, n: int): Task<string>\n"
        "    var t := p + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      var w := await Tick();\n"
        "      if f() > 100 then return t; end if;\n"
        "    end if;\n"
        "    if n = 3 then return t; end if;\n"
        "    return \"none\";\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3).Result);\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Result.Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx\n836\n");
}

// The local lives in a LAMBDA body and is captured by an inner lambda. Expected stdout "abcx3\n1036\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           lambda_body_local_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Use(p: string, n: int): string\n"
        "    var g: (int) -> string := lambda(k: int) => do\n"
        "      var t := p + \"x\" + k.ToString();\n"
        "      var f := lambda() => t.Length;\n"
        "      if k = 3 then return t; end if;\n"
        "      return \"none\" + f().ToString();\n"
        "    end;\n"
        "    return g(n);\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", 3));\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abcx3\n1036\n");
}

// The local lives in an ASYNC LAMBDA body. Expected stdout "k1\n850\n".
BEZEL_TEST(string_local_captured_and_returned_by_name_9727,
           async_lambda_local_spec_30_1) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static method Main(): int\n"
        "    var f: (int) -> Task<string> := async lambda(n: int) => do\n"
        "      var t := \"k\" + n.ToString();\n"
        "      var g := lambda() => t.Length;\n"
        "      var w := await Tick();\n"
        "      if n = 1 then\n"
        "        return t;\n"
        "      end if;\n"
        "      return \"none\" + g().ToString();\n"
        "    end;\n"
        "    Console.WriteLine(f(1).Result);\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + f(j mod 4).Result.Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "k1\n850\n");
}
