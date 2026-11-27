// Codegen - #9704 / section 28.9 + 27.5 (v0.360). Sibling of #9674.
//
// THE ISSUE. A closure LOCAL returned by a bare `return f;` that is a DIRECT
// statement of the declaring block leaked on every path where an EARLIER exit
// of that block (a `return g;` of something else, `return null;`, `throw`,
// `continue`, a `return` nested in an `if` / `while`) left first: one 64 B
// object per such pass, the output always right.
//
// WHY. #9674 armed a scope-end release for a return that sits BELOW a branch,
// but read a direct `return f;` as reached on every path. A return TRANSFERS the
// slot's reference (`returnedClosureLocalOwnsPlusOne`), so the early-exit path
// holds a reference nobody gives back. section 28.9: "every heap object is
// disposed exactly once"; section 27.5: each execution of a declaration binds a
// fresh variable.
//
// `runAotChecked` runs the program under ASan/LSan, so a leak (the bug), a
// double release and a use-after-free (the returned closure is CALLED after the
// return in every row) all flip `r.ran`; stdout pins the values.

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

// The issue's repro verbatim: pass n = 3 returns a different closure, the other three of four passes return `r` (value 0); 50 x 9 = 450.
BEZEL_TEST(direct_return_after_early_exit_closure_local_9704,
           early_return_of_other_closure_spec_28_9) {
    expectClean(program(
        "    var r := lambda() => 0;\n"
        "    if n = 3 then\n"
        "      return lambda() => 9;\n"
        "    end if;\n"
        "    return r;\n"), "450\n");
}

// Capturing twin with the early return naming a SECOND local: `r` is released on the n = 3 path, `g` is released on the others. 50 x (0 + 1 + 2 + 103) = 5300.
BEZEL_TEST(direct_return_after_early_exit_closure_local_9704,
           early_return_of_other_capturing_closure_spec_27_5) {
    expectClean(program(
        "    var r := lambda() => n;\n"
        "    var g := lambda() => n + 100;\n"
        "    if n = 3 then\n"
        "      return g;\n"
        "    end if;\n"
        "    return r;\n"), "5300\n");
}

// A scalar-ish early exit: `return null;` (nullable closure result). 150 calls of `r` add 0, 50 null results add 1 each.
BEZEL_TEST(direct_return_after_early_exit_closure_local_9704,
           early_return_null_spec_28_9) {
    expectClean(program(
        "    var r := lambda() => 0;\n"
        "    if n = 3 then\n"
        "      return null;\n"
        "    end if;\n"
        "    return r;\n",
        "(() -> int)?",
        kNullableCall), "50\n");
}

// An early `throw`: 50 caught passes add 1000 each.
BEZEL_TEST(direct_return_after_early_exit_closure_local_9704,
           early_throw_spec_28_9) {
    expectClean(program(
        "    var r := lambda() => 0;\n"
        "    if n = 3 then\n"
        "      throw new Exception(\"x\");\n"
        "    end if;\n"
        "    return r;\n",
        "() -> int",
        kTryCall), "50000\n");
}

// The early return sits in a nested `if`: 50 x 9 + 100 x 1 + 50 x 1 = 600.
BEZEL_TEST(direct_return_after_early_exit_closure_local_9704,
           early_return_in_nested_if_spec_28_9) {
    expectClean(program(
        "    var r := lambda() => 1;\n"
        "    if n > 0 then\n"
        "      if n = 3 then\n"
        "        return lambda() => 9;\n"
        "      end if;\n"
        "    end if;\n"
        "    return r;\n"), "600\n");
}

// The early return sits inside a `while`: same totals as the nested `if` row.
BEZEL_TEST(direct_return_after_early_exit_closure_local_9704,
           early_return_in_while_spec_28_9) {
    expectClean(program(
        "    var r := lambda() => 1;\n"
        "    var k := 0;\n"
        "    while k < 3 do\n"
        "      if n = 3 then\n"
        "        return lambda() => 9;\n"
        "      end if;\n"
        "      k := k + 1;\n"
        "    end while;\n"
        "    return r;\n"), "600\n");
}

// Two locals, the early return names `b` and the last one `a`: each is released on the path that does not return it. 50 x 2 + 150 x 1 = 250.
BEZEL_TEST(direct_return_after_early_exit_closure_local_9704,
           two_locals_early_return_of_second_spec_28_9) {
    expectClean(program(
        "    var a := lambda() => 1;\n"
        "    var b := lambda() => 2;\n"
        "    if n = 3 then\n"
        "      return b;\n"
        "    end if;\n"
        "    return a;\n"), "250\n");
}

// The swapped order: 50 x 1 + 150 x 2 = 350.
BEZEL_TEST(direct_return_after_early_exit_closure_local_9704,
           two_locals_early_return_of_first_spec_28_9) {
    expectClean(program(
        "    var a := lambda() => 1;\n"
        "    var b := lambda() => 2;\n"
        "    if n = 3 then\n"
        "      return a;\n"
        "    end if;\n"
        "    return b;\n"), "350\n");
}

// A `continue` before the direct `return r;` of a loop body: each pass's `r` (section 27.5) must be released on the `continue` path. 50 x 7 + 150 x 0 = 350.
BEZEL_TEST(direct_return_after_early_exit_closure_local_9704,
           continue_before_direct_return_spec_27_5) {
    expectClean(program(
        "    for var k in 0 ..< 3 do\n"
        "      var r := lambda() => k;\n"
        "      if n = 3 then\n"
        "        continue;\n"
        "      end if;\n"
        "      return r;\n"
        "    end for;\n"
        "    return lambda() => 7;\n"), "350\n");
}
