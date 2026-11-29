// Codegen - #9772 / §27.5 + §28.9 + §30.1 (v0.360).
//
// THE ISSUE. A `string` local captured by a lambda that outlives the frame
// (stored in an `Array<() -> int>`) and returned BY NAME was freed while the
// stored env still read it (heap-use-after-free) whenever the local is WRITTEN
// (by the frame or by a lambda), or the method is ASYNC. #4198 suppresses the
// env's content release and lets `return s;` hand the frame's one reference to
// the caller, which releases it; the next call of the stored lambda reads the
// freed string. #9754 fixed the never-written sync shape with a reference per
// holder; that does not work when the envs share a written cell (§27.5:
// "Modifications to a captured variable inside the lambda are visible outside,
// and vice versa"), and its entry slot does not survive a suspension.
//
// THE FIX. Such a local is owned by its capture CELL (#9848's model): the cell
// holds one reference to its current content (each write releases what it
// displaces), the frame and every env hold a counted reference to the cell,
// and the last of them releases the content. Every `return` of the local mints
// the caller's reference. §28.9: a runtime-managed value is released once,
// when its last holder lets go; the stored env is a holder.
//
// `runAotChecked` runs each program under ASan/LSan: a use-after-free (the
// bug), an over-release and a leak all flip the row. Each program calls Mk 200
// times, then calls every stored lambda; stdout pins the total.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

const char* kMain =
    "  end Mk;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      var r := MKCALL;\n"
    "      total := total + r.Length;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    var j := 0;\n"
    "    while j < fs.Count do\n"
    "      total := total + fs[j]();\n"
    "      j := j + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";

std::string mainWith(const std::string& call) {
    std::string m = kMain;
    m.replace(m.find("MKCALL"), 6, call);
    return m;
}

// `body` is Mk's body: `Mk(fs, n): string` stores lambdas into `fs`.
std::string syncProgram(const std::string& body) {
    return std::string(
               "module M;\n"
               "import System;\n"
               "public class Program\n"
               "  public static method Mk(fs: Array<() -> int>, n: int): "
               "string\n") +
           body + mainWith("Mk(fs, i)");
}

// The async twin: `Mk(fs, n): Task<string>`, read with `.Result`, and an
// awaitable `Tick()`.
std::string asyncProgram(const std::string& body) {
    return std::string(
               "module M;\n"
               "import System;\n"
               "public class Program\n"
               "  public static async method Tick(): Task<int>\n"
               "    return 1;\n"
               "  end Tick;\n"
               "  public static async method Mk(fs: Array<() -> int>, n: "
               "int): Task<string>\n") +
           body + mainWith("Mk(fs, i).Result");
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
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// A run that may leak (LSan's exit code) but printed `out` and reported no
// use-after-free, no other ASan error and no over-release.
void ranWithoutMemoryError(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// The LSan totals of a run: 0 / 0 when it printed no SUMMARY line.
void leakTotals(const JitResult& r, unsigned long long& bytes,
                unsigned long long& allocs) {
    bytes = 0;
    allocs = 0;
    const std::string text = diagnosticText(r);
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs)) {
        bytes = 0;
        allocs = 0;
    }
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    unsigned long long bytes = 0, allocs = 0;
    leakTotals(r, bytes, allocs);
    if (allocs != 0 || bytes != 0)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(allocs, 0ull);
    BEZEL_EXPECT_EQ(bytes, 0ull);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}

void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    didNotCrash(r, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's shape 1: the frame writes `s` after the escaping capture and returns it. Expected stdout "2580\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           issue_repro_written_after_the_capture_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    s := s + \"x\";\n"
            "    return s;\n"),
        "2580\n");
}

// The issue's shape 2: the write comes before the capture. Expected stdout "2580\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           written_before_the_capture_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    s := s + \"x\";\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    return s;\n"),
        "2580\n");
}

// The stored lambda itself writes `s` (each later call); the frame returns it. Expected stdout "2380\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           lambda_writes_the_local_then_return_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => do s := s + \"y\"; return s.Length; end);\n"
            "    return s;\n"),
        "2380\n");
}

// The lambda's write runs inside Mk, before the return, and again from Main. Expected stdout "2780\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           lambda_write_runs_before_the_return_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    var f := lambda() => do s := s + \"y\"; return s.Length; end;\n"
            "    fs.Add(f);\n"
            "    var k := f();\n"
            "    return s;\n"),
        "2780\n");
}

// Two frame writes after the capture. Expected stdout "2980\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           two_writes_after_the_capture_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    s := s + \"x\";\n"
            "    s := s + \"z\";\n"
            "    return s;\n"),
        "2980\n");
}

// The stored lambda reaches `s` through a nested lambda; the frame writes and returns it. Expected stdout "2580\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           nested_lambda_reads_the_written_local_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => do var g := lambda() => s.Length; return g(); end);\n"
            "    s := s + \"x\";\n"
            "    return s;\n"),
        "2580\n");
}

// The nested lambda is the writer. Expected stdout "2380\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           nested_lambda_writes_the_local_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => do var g := lambda() => do s := s + \"q\"; return s.Length; end; return g(); end);\n"
            "    return s;\n"),
        "2380\n");
}

// Returned by name on one call in three; the other calls return a literal. Expected stdout "1854\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           return_under_a_branch_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    s := s + \"x\";\n"
            "    if n mod 3 = 0 then\n"
            "      return s;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "1854\n");
}

// Even `n` returns before the write, odd `n` after it. Expected stdout "2380\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           return_then_write_order_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    if n mod 2 = 0 then\n"
            "      return s;\n"
            "    end if;\n"
            "    s := s + \"x\";\n"
            "    return s;\n"),
        "2380\n");
}

// An exit before the capture site (one call in four) and one after it. Expected stdout "2208\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           return_before_the_capture_site_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    if n mod 4 = 0 then\n"
            "      return s;\n"
            "    end if;\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    s := s + \"x\";\n"
            "    return s;\n"),
        "2208\n");
}

// Two stored lambdas share the one written cell. Expected stdout "4070\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           two_escaping_capturers_share_the_written_cell_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    fs.Add(lambda() => s.Length + 1);\n"
            "    s := s + \"x\";\n"
            "    return s;\n"),
        "4070\n");
}

// The capture runs twice per call, in a loop: two envs, one cell. Expected stdout "3870\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           capture_inside_a_loop_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    var k := 0;\n"
            "    while k < 2 do\n"
            "      fs.Add(lambda() => s.Length);\n"
            "      k := k + 1;\n"
            "    end;\n"
            "    s := s + \"x\";\n"
            "    return s;\n"),
        "3870\n");
}

// The write stores a literal over the heap string. Expected stdout "1200\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           literal_write_after_the_capture_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    s := \"lit\";\n"
            "    return s;\n"),
        "1200\n");
}

// Written and returned inside a loop. Expected stdout "2978\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           return_inside_a_loop_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    var k := 0;\n"
            "    while k < 3 do\n"
            "      s := s + \"x\";\n"
            "      if k = n mod 3 then\n"
            "        return s;\n"
            "      end if;\n"
            "      k := k + 1;\n"
            "    end;\n"
            "    return s;\n"),
        "2978\n");
}

// A stored lambda that only WRITES `s` (no read, so the escape walk keeps `s` releasable), run once in Mk; returned under a branch. Expected stdout "563\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           write_only_lambda_return_under_a_branch_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    var f := lambda() => do s := \"z\" + n.ToString(); return 1; end;\n"
            "    fs.Add(f);\n"
            "    var k := f();\n"
            "    if n mod 3 = 0 then\n"
            "      return s;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "563\n");
}

// The issue's shape 3: an async method, never written, an await between the capture and the return. Expected stdout "2180\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           async_never_written_await_after_the_capture_spec_30_1) {
    expectClean(
        asyncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    var w := await Tick();\n"
            "    return s;\n"),
        "2180\n");
}

// Async: written after the capture, an await between the write and the return. Expected stdout "2580\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           async_written_await_between_write_and_return_spec_30_1) {
    expectClean(
        asyncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    s := s + \"x\";\n"
            "    var w := await Tick();\n"
            "    return s;\n"),
        "2580\n");
}

// Async: the stored lambda is the writer. Expected stdout "2380\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           async_lambda_writes_the_local_spec_30_1) {
    expectClean(
        asyncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => do s := s + \"y\"; return s.Length; end);\n"
            "    var w := await Tick();\n"
            "    return s;\n"),
        "2380\n");
}

// Async: returned by name on one call in three, after an await. Expected stdout "1587\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           async_return_under_a_branch_spec_30_1) {
    expectClean(
        asyncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    var w := await Tick();\n"
            "    if n mod 3 = 0 then\n"
            "      return s;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "1587\n");
}

// Async: two stored lambdas, an await before the return. Expected stdout "3470\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           async_two_escaping_capturers_spec_30_1) {
    expectClean(
        asyncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    fs.Add(lambda() => s.Length + 1);\n"
            "    var w := await Tick();\n"
            "    return s;\n"),
        "3470\n");
}

// A stored lambda that only WRITES `s` (each later call); `s` returned on every path. Expected stdout "1290\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           write_only_lambda_return_on_every_path_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => do s := \"z\" + n.ToString(); return 1; end);\n"
            "    return s;\n"),
        "1290\n");
}

// The write-only stored lambda runs once inside Mk before the return. Expected stdout "890\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           write_only_lambda_run_before_the_return_spec_27_5) {
    expectClean(
        syncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    var f := lambda() => do s := \"z\" + n.ToString(); return 1; end;\n"
            "    fs.Add(f);\n"
            "    var k := f();\n"
            "    return s;\n"),
        "890\n");
}

// Async: the write-only stored lambda runs before an await and the return. Expected stdout "890\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           async_write_only_lambda_run_before_the_await_spec_30_1) {
    expectClean(
        asyncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    var f := lambda() => do s := \"z\" + n.ToString(); return 1; end;\n"
            "    fs.Add(f);\n"
            "    var k := f();\n"
            "    var w := await Tick();\n"
            "    return s;\n"),
        "890\n");
}

// Async: an exit before the capture site (one call in four), awaits on both sides of the capture. Expected stdout "1908\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           async_return_before_the_capture_site_spec_30_1) {
    expectClean(
        asyncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    var w := await Tick();\n"
            "    if n mod 4 = 0 then\n"
            "      return s;\n"
            "    end if;\n"
            "    fs.Add(lambda() => s.Length);\n"
            "    var w2 := await Tick();\n"
            "    return s;\n"),
        "1908\n");
}

// Async: a nested lambda reads `s`; the frame writes it after an await. Expected stdout "2580\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           async_nested_lambda_reads_the_written_local_spec_30_1) {
    expectClean(
        asyncProgram(
            "    var s := \"abc\" + n.ToString();\n"
            "    fs.Add(lambda() => do var g := lambda() => s.Length; return g(); end);\n"
            "    var w := await Tick();\n"
            "    s := s + \"x\";\n"
            "    return s;\n"),
        "2580\n");
}

// A capture on one branch only (even `n`). The UAF is gone; what LSan still
// reports is exactly the leak of the same program with `return "abc" + s;`
// in place of `return s;` (the never-returned twin, #9848's one-branch row),
// so the return by name adds nothing to it. Expected stdout "1935\n" and
// "2535\n".
BEZEL_TEST(string_local_written_capture_returned_9772,
           capture_on_one_branch_leaks_no_more_than_its_unreturned_twin_spec_28_9) {
    const std::string returned = syncProgram(
        "    var s := \"abc\" + n.ToString();\n"
        "    if n mod 2 = 0 then\n"
        "      fs.Add(lambda() => s.Length);\n"
        "    end if;\n"
        "    s := s + \"x\";\n"
        "    return s;\n");
    const std::string twin = syncProgram(
        "    var s := \"abc\" + n.ToString();\n"
        "    if n mod 2 = 0 then\n"
        "      fs.Add(lambda() => s.Length);\n"
        "    end if;\n"
        "    s := s + \"x\";\n"
        "    return \"abc\" + s;\n");
    // Both programs leak, so LSan makes them exit non-zero: pin the stdout
    // and the absence of any memory error instead of `didNotCrash`.
    JitResult r = runAotChecked(returned);
    ranWithoutMemoryError(r, "1935\n");
    JitResult t = runAotChecked(twin);
    ranWithoutMemoryError(t, "2535\n");
    unsigned long long rb = 0, ra = 0, tb = 0, ta = 0;
    leakTotals(r, rb, ra);
    leakTotals(t, tb, ta);
    std::cout << "    [ LEAK COUNT ] returned " << ra << " / " << rb
              << " B, twin " << ta << " / " << tb << " B\n";
    BEZEL_EXPECT_EQ(ra, ta);
    BEZEL_EXPECT_EQ(rb, tb);
}
