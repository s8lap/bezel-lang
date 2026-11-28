// Codegen - #9788 / §27.5 + §28.9 + §29.7 + §30.1 (v0.360).
//
// THE ISSUE. #9740 made a function-typed local `r` that a lambda captures
// carry a PENDING release from its declaration
// (armClosureLocalPendingRelease), so a `return` lowered before the capture
// site gives `r`'s closure back. It declined a STATE-MACHINE frame, so in an
// `async` method (and an iterator method, the same cause) a closure local
// followed by an early `return` / `yield break` lowered before its capture
// still leaked `r`'s closure, its env and its cell: 3800 B / 150 allocations
// per 200 calls of a local capture, 5000 B / 300 of the field-store repro.
//
// WHY IT COULD BE ADMITTED (as #9714 admitted the `string` twin). The local's
// pre-boxing alloca is a suspend-local that round-trips the frame at every
// await / yield, so the pending release reads the reference the local holds
// on every resumed path; at the capture site #9745's entry keeps the frame's
// reference in that slot, and the pending entry comes off.
//
// THE RULE. §27.5: a captured variable lives as long as its declaring scope,
// including on a path that never formed the closure. §28.9: every
// runtime-managed reference is released exactly once, when its last holder
// lets go. §29.7 / §30.1: a local of an async or iterator body lives across a
// suspension, and an exit of the body ends its scope.
//
// #9741 (OPEN, filed separately): the 8-byte capture CELL of a local that an
// ESCAPING lambda captures is not reclaimed; the rows that store the capturer
// into a field bound the leak to one cell per call that reached the capture.
//
// `runAotChecked` runs the program under ASan/LSan, so a use-after-free, a
// double release and a leak all flip `r.ran`; stdout pins the values.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// An ASYNC `Use(n, h): Task<int>`; Main calls it 200 times with n = j mod 4
// (50 calls of each n) and sums `.Result`. `Tick(k)` throws for k = 2.
std::string asyncProgram(const std::string& useBody) {
    return
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int := lambda() => 0;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static async method Tick(k: int): Task<int>\n"
        "    if k = 2 then\n"
        "      throw new InvalidOperationException(\"x\");\n"
        "    end if;\n"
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

// An ITERATOR `Gen(n, h): IEnumerable<int>`; Main sums every yielded value
// over 200 calls with n = j mod 4.
std::string iteratorProgram(const std::string& genBody) {
    return
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int := lambda() => 0;\n"
        "end Holder;\n"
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

// The escaping-capture shapes still leak the 8-byte capture CELL of `r`
// (#9741), once per call that reached the capture site: `maxCells` calls. The
// stdout must be right, the run must not trip ASan (no use-after-free, no
// over-release), and the leak must be NO MORE than those cells: each leaked
// closure adds 64 B + its env + its cell on top. A fix of #9741 only
// tightens this.
void expectOnlyCellsLeak(const std::string& src, const std::string& out,
                         unsigned long long maxCells) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected at most " << maxCells
                  << " cell(s) of 8 bytes)\n";
    BEZEL_EXPECT_TRUE(!sawSummary || leakedAllocs <= maxCells);
    BEZEL_EXPECT_TRUE(!sawSummary || leakedBytes <= maxCells * 8ull);
}

}  // namespace

// ---------------------------------------------------------------------------
// async: a `return` lowered before the capture site.
// ---------------------------------------------------------------------------

// The issue's probe (e01): the early return precedes an await and the field
// store. Base: 5000 B / 300 allocations. Expected sum 50 * (5 + 13 + 14 + 15).
BEZEL_TEST(closure_local_capture_state_machine_early_return_9788,
           async_issue_repro_field_store_after_early_return_spec_27_5) {
    expectOnlyCellsLeak(asyncProgram(
        "    var r := lambda() => n + 1;\n"
        "    if n = 0 then\n"
        "      return 5;\n"
        "    end if;\n"
        "    var t := await Tick(1);\n"
        "    h.F := lambda() => r() + 10;\n"
        "    return h.F() + t;\n"), "2350\n", 150);
}

// A local capturer after the early return. Base: 3800 B / 150. Expected sum 2350.
BEZEL_TEST(closure_local_capture_state_machine_early_return_9788,
           async_local_capture_after_early_return_spec_28_9) {
    expectClean(asyncProgram(
        "    var r := lambda() => n + 1;\n"
        "    if n = 0 then\n"
        "      return 5;\n"
        "    end if;\n"
        "    var t := await Tick(1);\n"
        "    var g := lambda() => r() + 10;\n"
        "    return g() + t;\n"), "2350\n");
}

// The early return follows the await: `r` round-trips the frame before the
// exit releases it. Base: 3800 B / 150. Expected sum 2350.
BEZEL_TEST(closure_local_capture_state_machine_early_return_9788,
           async_early_return_after_await_spec_30_1) {
    expectClean(asyncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var t := await Tick(1);\n"
        "    if n = 0 then\n"
        "      return 5;\n"
        "    end if;\n"
        "    var g := lambda() => r() + 10;\n"
        "    return g() + t;\n"), "2350\n");
}

// Two early returns, one on each side of the await, before a field store.
// Base: 8400 B / 400. Expected sum 50 * (5 + 1 + 14 + 15).
BEZEL_TEST(closure_local_capture_state_machine_early_return_9788,
           async_two_early_returns_before_field_store_spec_27_5) {
    expectOnlyCellsLeak(asyncProgram(
        "    var r := lambda() => n + 1;\n"
        "    if n = 0 then\n"
        "      return 5;\n"
        "    end if;\n"
        "    var t := await Tick(1);\n"
        "    if n = 1 then\n"
        "      return t;\n"
        "    end if;\n"
        "    h.F := lambda() => r() + 10;\n"
        "    return h.F() + t;\n"), "1750\n", 100);
}

// A loop-body closure local with an await per pass; the return leaves from
// inside the loop. Base: 4400 B / 200. Expected sum 50 * (5 + 9 + 12 + 15).
BEZEL_TEST(closure_local_capture_state_machine_early_return_9788,
           async_loop_body_local_early_return_spec_29_7) {
    expectClean(asyncProgram(
        "    var s := 0;\n"
        "    for var k in 0 ..< 3 do\n"
        "      var r := lambda() => n + k;\n"
        "      if n = 0 then\n"
        "        return 5;\n"
        "      end if;\n"
        "      var t := await Tick(1);\n"
        "      var g := lambda() => r() + t;\n"
        "      s := s + g();\n"
        "    end for;\n"
        "    return s;\n"), "2050\n");
}

// An awaited call that throws for n = 2 and is caught, then the early return.
// Base: 3800 B / 150. Expected sum 50 * (5 + 3 + 10 + 5).
BEZEL_TEST(closure_local_capture_state_machine_early_return_9788,
           async_caught_await_then_early_return_spec_29_7) {
    expectClean(asyncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var t := 7;\n"
        "    try\n"
        "      t := await Tick(n);\n"
        "    catch\n"
        "      InvalidOperationException => Console.Write(\"\"),\n"
        "    end try;\n"
        "    if n = 0 then\n"
        "      return 5;\n"
        "    end if;\n"
        "    var g := lambda() => r() + t;\n"
        "    return g();\n"), "1150\n");
}

// `r` is an ALIAS of another closure local (it owns a reference of its own).
// Base: 3800 B / 150. Expected sum 50 * (5 + 15 + 17 + 19).
BEZEL_TEST(closure_local_capture_state_machine_early_return_9788,
           async_alias_closure_local_early_return_spec_28_9) {
    expectClean(asyncProgram(
        "    var b := lambda() => n + 1;\n"
        "    var r := b;\n"
        "    if n = 0 then\n"
        "      return 5;\n"
        "    end if;\n"
        "    var t := await Tick(1);\n"
        "    var g := lambda() => r() + 10;\n"
        "    return g() + t + b();\n"), "2800\n");
}

// ---------------------------------------------------------------------------
// iterator: a `yield break` lowered before the capture site (same cause).
// ---------------------------------------------------------------------------

// Field store after a yield. Base: 5000 B / 300. Expected sum 50 * (13 + 14 + 15).
BEZEL_TEST(closure_local_capture_state_machine_early_return_9788,
           iterator_field_store_after_yield_break_spec_27_5) {
    expectOnlyCellsLeak(iteratorProgram(
        "    var r := lambda() => n + 1;\n"
        "    if n = 0 then\n"
        "      yield break;\n"
        "    end if;\n"
        "    yield return 1;\n"
        "    h.F := lambda() => r() + 10;\n"
        "    yield return h.F();\n"), "2100\n", 150);
}

// A local capturer; the early exit yields first. Base: 3800 B / 150.
// Expected sum 50 * (7 + 13 + 14 + 15).
BEZEL_TEST(closure_local_capture_state_machine_early_return_9788,
           iterator_local_capture_after_yield_break_spec_30_1) {
    expectClean(iteratorProgram(
        "    var r := lambda() => n + 1;\n"
        "    if n = 0 then\n"
        "      yield return 7;\n"
        "      yield break;\n"
        "    end if;\n"
        "    yield return 1;\n"
        "    var g := lambda() => r() + 10;\n"
        "    yield return g();\n"), "2450\n");
}
