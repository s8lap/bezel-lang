// Codegen - #9773 / §28.9 + §27.5 + §30.5 (v0.360).
//
// THE ISSUE. A `string` local that a lambda in a DEEPER scope overwrites
// (`if n > 1 then var f := lambda() => do t := "lit"; end; f(); ... end if;`)
// aborted the plain build with §28.9's guard, "refcount over-release (string)
// - two releases for one reference", within a few calls. The ASan build
// printed the right result, so the ASan/LSan matrix of #9712 / #9726 saw it
// clean. It surfaced when #9712 (sync) and #9726 (async) admitted a local
// returned by name only under a branch, which turned the issue's shape (the
// local is returned when n = 3) eligible; the rows without a `return t;` below
// show the same abort.
//
// WHY. A plain `:=` to the local inside a lambda body is not an escape for the
// string-release walk, so the local keeps its scope-end `stringRelease` entry.
// The capture site then rebinds that entry (rebindDisposalSlot) onto the cell
// HOLDER, a slot whose value is the capture cell's pointer, and the scope-end
// release handed the CELL to bz_string_release. In the deeper-scope shape the
// cell is still live at that point (the owner scope's deferred content
// release, `capturedCellContentRelease`, gives the cell's string back and the
// cell is freed after the entry runs), so the runtime read a refcount 24 bytes
// into an 8-byte cell. When the lambda sits in the declaring scope the cell is
// freed and the holder nulled first, so the stray release saw null.
//
// THE FIX. A `stringRelease` entry whose slot is a cell holder releases
// nothing: the cell's own accounting (the deferred content release with its
// pre-boxing fallback, or the env destructor) gives the value back.
//
// Each row runs the program TWICE: `runAot` on a plain build (the leg that
// aborted) and `runAotChecked` under ASan/LSan (a leak, a double release or a
// use-after-free the fix might trade it for). 300 calls with n = j mod 8, so
// n = 0..3 occur 38 times each and n = 4..7 37 times each; the program prints
// the summed length of the returned strings.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// `Use(p, n)` is the method under test (async: `Task<string>` read through
// `.Result`); Main sums the lengths of 300 results.
std::string program(const std::string& useBody, bool async) {
    std::string s =
        "module M;\n"
        "import System;\n"
        "public class Program\n";
    if (async)
        s += "  public static async method Tick(): Task<int>\n"
             "    return 1;\n"
             "  end Tick;\n"
             "  public static async method Use(p: string, n: int): "
             "Task<string>\n";
    else
        s += "  public static method Use(p: string, n: int): string\n";
    s += useBody;
    s += "  end Use;\n"
         "  public static method Main(): int\n"
         "    var total := 0;\n"
         "    for var j in 0 ..< 300 do\n"
         "      total := total + Use(\"pp\" + j.ToString(), j mod 8)";
    s += async ? ".Result.Length;\n" : ".Length;\n";
    s += "    end for;\n"
         "    Console.WriteLine($\"{total}\");\n"
         "    return 0;\n"
         "  end Main;\n"
         "end Program;\n";
    return s;
}

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void didNotCrash(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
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

void expectClean(const std::string& src, const std::string& out) {
    // The plain build: the leg the over-release aborted.
    JitResult plain = runAot(src);
    didNotCrash(plain, out);
    // ASan/LSan: no leak, double release or use-after-free in its place.
    JitResult checked = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(checked));
    didNotCrash(checked, out);
    assertNoLeak(checked);
}

}  // namespace

// The issue's repro (corpus case s30_5_9583): an async body, the lambda
// writes a literal, an `await` between the capture and the call, the local
// returned when n = 3. §30.5: a `Task<string>` result carries no ownership
// obligation across the await, so `.Result` reads the intact string. n = 3
// (38 calls) returns "lit" (3): 114; the other 262 return "none": 1048.
BEZEL_TEST(string_local_written_by_deeper_lambda_9773,
           issue_repro_async_literal_written_returned_under_branch_spec_30_5) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := \"lit\"; end;\n"
        "      var w := await Tick();\n"
        "      f();\n"
        "      if n = 3 then\n"
        "        return t;\n"
        "      end if;\n"
        "    end if;\n"
        "    return \"none\";\n",
        /*async=*/true), "1162\n");
}

// The issue's async shape with a heap string written (`p + "L"`). n = 3
// returns len(p) + 1 = 3 + digits(j): 38 calls, j = 3 (1 digit), 12 values of
// 2 digits, 25 of 3: 114 + 1 + 24 + 75 = 214; the rest 1048. Expected 1262.
BEZEL_TEST(string_local_written_by_deeper_lambda_9773,
           async_heap_string_written_returned_under_branch_spec_30_5) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := p + \"L\"; end;\n"
        "      var w := await Tick();\n"
        "      f();\n"
        "      if n = 3 then\n"
        "        return t;\n"
        "      end if;\n"
        "    end if;\n"
        "    return \"none\";\n",
        /*async=*/true), "1262\n");
}

// The SYNC twin (review r43-rev-h54, probe m07_sync). §27.5: the lambda's
// write is visible to the body, so `return t;` yields "lit". Expected 1162.
BEZEL_TEST(string_local_written_by_deeper_lambda_9773,
           sync_literal_written_returned_under_branch_spec_27_5) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := \"lit\"; end;\n"
        "      f();\n"
        "      if n = 3 then\n"
        "        return t;\n"
        "      end if;\n"
        "    end if;\n"
        "    return \"none\";\n",
        /*async=*/false), "1162\n");
}

// No `return t;` at all: the local is read after the branch. The abort does
// not depend on the return-by-name admission. n > 1 (224 calls) reads "lit"
// (length 3) and returns "y" (1); n <= 1 (76 calls) returns "none" (4): 224 +
// 304. Expected 528.
BEZEL_TEST(string_local_written_by_deeper_lambda_9773,
           sync_written_in_a_branch_then_read_without_a_return_spec_28_9) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := \"lit\"; end;\n"
        "      f();\n"
        "    end if;\n"
        "    if t.Length = 3 then\n"
        "      return \"y\";\n"
        "    end if;\n"
        "    return \"none\";\n",
        /*async=*/false), "528\n");
}

// The async twin of the row above, with an `await` between the capture and
// the call. Expected 528.
BEZEL_TEST(string_local_written_by_deeper_lambda_9773,
           async_written_in_a_branch_then_read_without_a_return_spec_30_5) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := \"lit\"; end;\n"
        "      var w := await Tick();\n"
        "      f();\n"
        "    end if;\n"
        "    if t.Length = 3 then\n"
        "      return \"y\";\n"
        "    end if;\n"
        "    return \"none\";\n",
        /*async=*/true), "528\n");
}

// The capture sits in a branch inside a `while` body; the local is returned
// after the loop when n = 3 (the lambda ran at i = 2). Expected 1162.
BEZEL_TEST(string_local_written_by_deeper_lambda_9773,
           written_by_a_lambda_in_a_loop_branch_then_returned_spec_28_9) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    var i := 0;\n"
        "    while i < n do\n"
        "      if i = 2 then\n"
        "        var f := lambda() => do t := \"lit\"; end;\n"
        "        f();\n"
        "      end if;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    if n = 3 then\n"
        "      return t;\n"
        "    end if;\n"
        "    return \"none\";\n",
        /*async=*/false), "1162\n");
}

// The lambda writes the local and then throws (n = 5): the unwind edge out of
// the branch runs the same releases. n = 3 returns "lit" (38 x 3 = 114), n = 5
// returns "caught" (37 x 6 = 222), the other 225 return "none" (900).
// Expected 1236.
BEZEL_TEST(string_local_written_by_deeper_lambda_9773,
           lambda_writes_then_throws_unwind_edge_spec_28_9) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    try\n"
        "      if n > 1 then\n"
        "        var f := lambda() => do\n"
        "          t := \"lit\";\n"
        "          if n = 5 then\n"
        "            throw new InvalidOperationException(\"e\");\n"
        "          end if;\n"
        "        end;\n"
        "        f();\n"
        "        if n = 3 then\n"
        "          return t;\n"
        "        end if;\n"
        "      end if;\n"
        "    catch\n"
        "      InvalidOperationException => do\n"
        "        return \"caught\";\n"
        "      end\n"
        "    end try;\n"
        "    return \"none\";\n",
        /*async=*/false), "1236\n");
}

// Control (green before and after the fix): the lambda sits in the DECLARING
// scope, where the cell is freed and its holder nulled before the stray
// release ran. Every call returns "none". Expected 1200.
BEZEL_TEST(string_local_written_by_deeper_lambda_9773,
           control_lambda_in_the_declaring_scope_spec_27_5) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    var f := lambda() => do t := \"lit\"; end;\n"
        "    f();\n"
        "    var k := t.Length;\n"
        "    return \"none\";\n",
        /*async=*/false), "1200\n");
}
