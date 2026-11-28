// Codegen - #9718 / section 27.5 + 28.9 (v0.360). Sibling of #9704 / #9674.
//
// THE ISSUE. A closure LOCAL `r` that a lambda captures, and that the method also
// returns by name (`return r;`), leaked the closure and its environment on every
// path that left WITHOUT `return r;`: an early `return lambda() => r() + 100;`
// (or `return w;` over a `w` that captures `r`) in a branch. 3800 B in 150
// allocations over 200 calls, the output always right.
//
// WHY. #4198 suppressed the envdtor's content release of a captured local that
// is returned by name, because the return TRANSFERS the frame's reference. The
// first capture takes that same reference over for its env, so on any other
// exit nothing gave it back. The fix resolves the conflict at the return: the
// envdtor releases as for any captured local and `return r;` takes a reference
// of its own when a capture cell holds the value. section 28.9: every heap
// object is disposed exactly once; section 27.5: a captured variable is shared
// by the closures that capture it.
//
// `runAotChecked` runs under ASan/LSan, so a leak (the bug), a double release
// and a use-after-free (the returned closure is CALLED after the return in
// every row) all flip `r.ran`; stdout pins the values.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `Use(n)` is the method under test; Main calls it 200 times with n = j mod 4
// (so n = 3 is taken one pass in four), CALLS the closure it returns and sums
// the results. `callStmts` replaces the default call for rows that need a
// `try` (throw) or a null test (nullable result).
const char* const kPlainCall =
    "      var f := Use(j mod 4);\n"
    "      total := total + f();\n";
const char* const kTryCall =
    "      try\n"
    "        var f := Use(j mod 4);\n"
    "        total := total + f();\n"
    "      catch\n"
    "        Exception => total := total + 1000;\n"
    "      end try;\n";
const char* const kStringCall =
    "      var f := Use(j mod 4);\n"
    "      total := total + f().Length;\n";
const char* const kNullableCall =
    "      var f := Use(j mod 4);\n"
    "      if f <> null then\n"
    "        total := total + f();\n"
    "      else\n"
    "        total := total + 1;\n"
    "      end if;\n";

std::string program(const std::string& useBody,
                    const std::string& retType = "() -> int",
                    const std::string& call = kPlainCall) {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Use(n: int): " + retType + "\n" +
        useBody +
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n" +
        call +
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
// The issue's repro: the n = 3 pass returns a lambda capturing `r`, the other passes return `r` itself. 50 x (104 + 1 + 2 + 3) = 5500.
BEZEL_TEST(closure_local_returned_by_name_early_return_9718,
           repro_early_return_of_capturing_lambda_spec_28_9) {
    expectClean(program(
        "    var r := lambda() => n + 1;\n"
        "    if n = 3 then\n"
        "      return lambda() => r() + 100;\n"
        "    end if;\n"
        "    return r;\n",
        "() -> int",
        kPlainCall), "5500\n");
}

// The early return names a closure `w` that captures `r`. Same totals, 5500.
BEZEL_TEST(closure_local_returned_by_name_early_return_9718,
           early_return_of_closure_capturing_r_spec_27_5) {
    expectClean(program(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    if n = 3 then\n"
        "      return w;\n"
        "    end if;\n"
        "    return r;\n",
        "() -> int",
        kPlainCall), "5500\n");
}

// `w` is called before the branch; the early return names it. 5500.
BEZEL_TEST(closure_local_returned_by_name_early_return_9718,
           early_return_of_capturing_closure_called_first_spec_27_5) {
    expectClean(program(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    var x := w();\n"
        "    if n = 3 then\n"
        "      return w;\n"
        "    end if;\n"
        "    return r;\n",
        "() -> int",
        kPlainCall), "5500\n");
}

// Reversed: the early branch returns `r` and the fall-through returns a capturing lambda. 50 x (4 + 101 + 102 + 103) = 15500.
BEZEL_TEST(closure_local_returned_by_name_early_return_9718,
           reversed_branches_return_r_early_spec_28_9) {
    expectClean(program(
        "    var r := lambda() => n + 1;\n"
        "    if n = 3 then\n"
        "      return r;\n"
        "    end if;\n"
        "    return lambda() => r() + 100;\n",
        "() -> int",
        kPlainCall), "15500\n");
}

// `g` captures `r` and is called twice, then returned early. 50 x (11 + 1 + 2 + 3) = 850.
BEZEL_TEST(closure_local_returned_by_name_early_return_9718,
           capturing_closure_called_twice_before_early_return_spec_27_5) {
    expectClean(program(
        "    var r := lambda() => n + 1;\n"
        "    var g := lambda() => r() + 7;\n"
        "    var a := g() + g();\n"
        "    if n = 3 then\n"
        "      return g;\n"
        "    end if;\n"
        "    return r;\n",
        "() -> int",
        kPlainCall), "850\n");
}

// The early return sits in a `try` with a `finally`. 5500.
BEZEL_TEST(closure_local_returned_by_name_early_return_9718,
           early_return_inside_try_finally_spec_28_9) {
    expectClean(program(
        "    var r := lambda() => n + 1;\n"
        "    try\n"
        "      if n = 3 then\n"
        "        return lambda() => r() + 100;\n"
        "      end if;\n"
        "      return r;\n"
        "    finally\n"
        "      n := n;\n"
        "    end try;\n",
        "() -> int",
        kPlainCall), "5500\n");
}

// The early return of a closure over `r` sits in an `if` block that declares it. 50 x (11 + 1 + 2 + 3) = 850.
BEZEL_TEST(closure_local_returned_by_name_early_return_9718,
           early_return_of_closure_over_r_in_block_spec_27_5) {
    expectClean(program(
        "    var r := lambda() => n + 1;\n"
        "    if n = 3 then\n"
        "      var w := lambda() => r() + 7;\n"
        "      return w;\n"
        "    end if;\n"
        "    return r;\n",
        "() -> int",
        kPlainCall), "850\n");
}

// Nullable result type `(() -> int)?`: the early return is a capturing lambda. 5500.
BEZEL_TEST(closure_local_returned_by_name_early_return_9718,
           nullable_closure_result_spec_28_9) {
    expectClean(program(
        "    var r: (() -> int)? := lambda() => n + 1;\n"
        "    if n = 3 then\n"
        "      return lambda() => r!() + 100;\n"
        "    end if;\n"
        "    return r;\n",
        "(() -> int)?",
        kNullableCall), "5500\n");
}

// `w` is declared before the branch and returned from it, with an unrelated local call after. 5500.
BEZEL_TEST(closure_local_returned_by_name_early_return_9718,
           early_return_of_closure_after_unrelated_call_spec_28_9) {
    expectClean(program(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    if n = 3 then\n"
        "      return w;\n"
        "    end if;\n"
        "    var w2 := w();\n"
        "    return r;\n",
        "() -> int",
        kPlainCall), "5500\n");
}

// A string local captured by `r`; the early lambda wraps `r`. Lengths: 50 x (2 + 2 + 2 + 3) = 450.
BEZEL_TEST(closure_local_returned_by_name_early_return_9718,
           string_captured_by_returned_closure_spec_28_9) {
    expectClean(program(
        "    var s := $\"v{n}\";\n"
        "    var r := lambda() => s;\n"
        "    if n = 3 then\n"
        "      return lambda() => r() + \"!\";\n"
        "    end if;\n"
        "    return r;\n",
        "() -> string",
        kStringCall), "450\n");
}

// fix-forward #9718: the return takes its own reference only for a capturer
// whose env is known to die (confinedCapturerLambdas_). A capturer bound to a
// local that the body only CALLS, here inside a loop, is one: its env dies at
// scope end and releases `r`. 50 x (1 + 2 + 3 + 9) = 750. (The shapes the
// fix-forward declines, a capturer stored in a field or captured again, leak
// on the base as well (#9143 among them), so no clean row can pin them; the
// handback carries their measured base / e6601dc2b / tip numbers.)
BEZEL_TEST(closure_local_returned_by_name_early_return_9718,
           capturer_called_in_loop_then_return_r_spec_28_9) {
    expectClean(program(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    var a := 0;\n"
        "    for var i in 0 ..< 3 do\n"
        "      a := a + w();\n"
        "    end for;\n"
        "    if n = 3 then\n"
        "      return lambda() => 9;\n"
        "    end if;\n"
        "    return r;\n",
        "() -> int",
        kPlainCall), "750\n");
}
