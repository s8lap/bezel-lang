// Regression test for issue #9738 - a non-nullable `string` LOCAL that an
// ESCAPING lambda captures and that the body WRITES (after the capture, before
// it, or from another lambda sharing the cell) leaked its 8 B capture cell once
// per pass. It is the residual #9731's fix left: #9731 admitted the plain
// string local into the counted-cell protocol only while #2706's
// `suppressContentRcInEnvdtor` was clear, and a written cell sets it.
//
// THE RULE. §27.5 (v0.360): "Captured variables are heap-allocated in a
// closure object" - the capture CELL is the storage the captured variable
// lives in, and "each execution of its declaration binds a fresh variable" -
// and §28.9 (v0.360): every such cell is reclaimed exactly once, by whoever
// lets go LAST.
//
// THE FIX. #2706's suppression is looked past for the counted CELL: with the
// content release suppressed no envdtor reads the cell's content at all, so
// counting the cell leaves the content's accounting where it was (#9625's
// argument for the written, loop-shared PARAMETER). The rows use literal
// strings, whose release is a no-op, so the cell is the only heap object each
// pass allocates and LeakSanitizer must count 0; the written cell's FINAL heap
// value is the separate #2718 / #9380 residue and is not pinned here.
//
// MEASURED on r30-c1 @ 122ff9708 (every row): "SUMMARY: AddressSanitizer: 1600
// byte(s) leaked in 200 allocation(s)", output correct.
//
// ORACLE. `runAotChecked` (ASan + LeakSanitizer over the generated module);
// each row asserts the program's own output, which the fix does not change.
//
// per §27.5, §28.9, v0.360 (issue #9738)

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

}  // namespace

// ROW 1 - the ISSUE'S REPRO verbatim: a loop-body `string` local, an escaping
// lambda assigned to a function local declared outside the loop, and the local
// REASSIGNED after the capture. The closure reads the cell, so f() is
// len("mm") = 2.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_reassigned_after_escaping_capture_cell_leak_9738,
           issue_repro_reassigned_after_capture_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main()
    var f: () -> int := lambda() => 0;
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "n";
      f := lambda() => s.Length;
      s := "mm";
      i := i + 1;
    end;
    total := total + f();
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "2\n");
}

// ROW 2 - the write comes BEFORE the capture (still #2706's assigned
// variable). f() reads "mm": 2.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_reassigned_after_escaping_capture_cell_leak_9738,
           reassigned_before_capture_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main(): int
    var f: () -> int := lambda() => 0;
    var i := 0;
    while i < 200 do
      var s := "n";
      s := "mm";
      f := lambda() => s.Length;
      i := i + 1;
    end while;
    Console.WriteLine($"{f()}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "2\n");
}

// ROW 3 - the write sits inside a SECOND lambda that shares the cell. Each
// pass: f() = 1, g() writes "mmm" and returns 0, f() = 3, i.e. 4 x 200 = 800;
// after the loop the last pass's cell holds "mmm": 3 + 0 + 3. Expected 806.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_reassigned_after_escaping_capture_cell_leak_9738,
           written_inside_second_lambda_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main(): int
    var f: () -> int := lambda() => 0;
    var g: () -> int := lambda() => 0;
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "n";
      f := lambda() => s.Length;
      g := lambda() => do s := "mmm"; return 0; end;
      total := total + f();
      total := total + g();
      total := total + f();
      i := i + 1;
    end while;
    total := total + f() + g() + f();
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "806\n");
}

// ROW 4 - TWO escaping lambdas share one cell, written after both captures:
// (2 + 2) x 200 + 4 = 804.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_reassigned_after_escaping_capture_cell_leak_9738,
           two_escaping_lambdas_share_the_cell_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main(): int
    var f: () -> int := lambda() => 0;
    var g: () -> string := lambda() => "";
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "n";
      f := lambda() => s.Length;
      g := lambda() => s;
      s := "mm";
      total := total + f() + g().Length;
      i := i + 1;
    end while;
    total := total + f() + g().Length;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "804\n");
}

// ROW 5 - the lambda is ADDED TO A COLLECTION and the local reassigned after.
// §27.5: each pass binds a fresh variable, so every closure reads its own
// cell's "mm": 2 x 200 = 400.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_reassigned_after_escaping_capture_cell_leak_9738,
           added_to_collection_then_reassigned_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main(): int
    var fs := new Array<() -> int>();
    var i := 0;
    while i < 200 do
      var s := "n";
      fs.Add(lambda() => s.Length);
      s := "mm";
      i := i + 1;
    end while;
    var total := 0;
    for var g in fs do
      total := total + g();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "400\n");
}

// ROW 6 - the closure is called BEFORE and AFTER the write: it reads through
// the cell, so each pass adds 1 + 2; plus the final f() = 2. Expected 602.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_reassigned_after_escaping_capture_cell_leak_9738,
           called_before_and_after_the_write_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main(): int
    var f: () -> int := lambda() => 0;
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "n";
      f := lambda() => s.Length;
      total := total + f();
      s := "mm";
      total := total + f();
      i := i + 1;
    end while;
    total := total + f();
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "602\n");
}

// ROW 7 - an ASYNC method (a state-machine frame), the write after an
// `await`: 50 calls x f() = 2. Expected 100.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_reassigned_after_escaping_capture_cell_leak_9738,
           async_method_written_across_await_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static async method Work(n: int): Task<int>
    var f: () -> int := lambda() => 0;
    var i := 0;
    while i < n do
      var s := "n";
      f := lambda() => s.Length;
      await Task.Delay(0);
      s := "mm";
      i := i + 1;
    end while;
    return f();
  end Work;
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 50 do
      total := total + Program.Work(4).Result;
      i := i + 1;
    end while;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "100\n");
}

// ROW 8 - an ITERATOR body (a state-machine frame), the write before each
// `yield return f()`: 50 enumerations x 4 yields x 2. Expected 400.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_reassigned_after_escaping_capture_cell_leak_9738,
           iterator_body_written_after_capture_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Gen(n: int): IEnumerable<int>
    var f: () -> int := lambda() => 0;
    var i := 0;
    while i < n do
      var s := "n";
      f := lambda() => s.Length;
      s := "mm";
      yield return f();
      i := i + 1;
    end while;
  end Gen;
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 50 do
      for var v in Program.Gen(4) do
        total := total + v;
      end for;
      i := i + 1;
    end while;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "400\n");
}

// ROW 9 - the cell is captured by a NESTED lambda inside the escaping one,
// whose holder is counted from the nested body: 2 x 200 + 2. Expected 402.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_reassigned_after_escaping_capture_cell_leak_9738,
           nested_lambda_capture_written_after_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main(): int
    var f: () -> int := lambda() => 0;
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "n";
      f := lambda() => do
        var g := lambda() => s.Length;
        return g();
      end;
      s := "mm";
      total := total + f();
      i := i + 1;
    end while;
    total := total + f();
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "402\n");
}

// ROW 10 - the closure escapes through a CLASS FIELD it is stored into:
// 2 x 200. Expected 400.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_reassigned_after_escaping_capture_cell_leak_9738,
           assigned_to_class_field_in_loop_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;
public class Program
  public static method Main(): int
    var h := new Holder();
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "n";
      h.fn := lambda() => s.Length;
      s := "mm";
      total := total + h.fn();
      i := i + 1;
    end while;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "400\n");
}
