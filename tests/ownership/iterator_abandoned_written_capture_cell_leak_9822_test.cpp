// Regression test for issue #9822 - a SYNC (or async) ITERATOR body that
// captures a local in an escaping lambda and WRITES it, abandoned by `break`,
// `return` or a throwing loop body, leaked the local's capture cell once per
// enumeration.
//
// THE RULE. §27.5 (v0.360): a captured variable lives in a heap cell for as
// long as its longest holder; §28.9 (v0.360): a runtime-managed reference is
// released exactly once, by whoever lets go LAST; §29.7: abandoning an iterator
// disposes its frame as if the body had exited at the suspension point. The
// frame holds one counted reference on the cell (#4509). Run to exhaustion,
// the root scope's exit drops it. Abandoned, the Dispose snapshot replayed
// every scope-end entry EXCEPT the cell release (#3500's exclusion list), so
// the frame's reference was never dropped and the cell leaked: one 8 B cell
// per enumeration, output correct.
//
// THE FIX. The yield snapshot records the cell release as a frame-field
// action (`IterCleanup::Kind::CellRelease`), which Dispose replays by
// releasing the cell held in the holder's frame field and nulling it. An env
// that still holds the cell (the escaping lambda, called AFTER the
// abandonment: every row calls it) keeps it alive; the last holder frees it.
//
// MEASURED on r30-c1 @ 5edaeae92: each red row reports a leak of exactly its
// abandoned cells (1600 B / 200 allocations; 800 B / 200 for the int local;
// 800 B / 100 for the half-abandoned two-lambda row), output correct. The two
// controls are green on both arms: they pin the paths the replay must NOT
// touch (a capture site not reached on the path, and an iterator that throws).
//
// ORACLE. `runAotChecked` (ASan + LeakSanitizer over the generated module).
//
// per §27.5, §28.9, §29.7, v0.360 (issue #9822)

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

// ROW 1 - the ISSUE'S REPRO verbatim: a string local written after an escaping lambda (stored in a field) captured it, the enumeration abandoned by `break`; the lambda is called after the abandonment and reads the written value.
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(iterator_abandoned_written_capture_cell_leak_9822,
           issue_repro_break_spec_27_5_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;
public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var s := "a" + n.ToString();
    h.fn := lambda() => s.Length;
    yield return s.Length;
    s := "bbbb" + n.ToString();
    yield return h.fn();
    yield return 7;
  end Gen;
  public static method Main()
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 200 do
      for var v in Program.Gen(h, i) do
        total := total + v;
        if v > 3 then break; end if;
      end for;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "2270\n");
}

// ROW 2 - two escaping lambdas share the cell, one a WRITER called after the abandonment; half the enumerations are abandoned. Literal strings, so the cell is the only heap object.
// RED on r30-c1: 800 byte(s) leaked in 100 allocation(s).
BEZEL_TEST(iterator_abandoned_written_capture_cell_leak_9822,
           two_lambdas_one_writer_break_spec_27_5_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Holder
  public a: () -> int := lambda() => 0;
  public b: () -> int := lambda() => 0;
end Holder;
public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var s := "aa";
    h.a := lambda() => s.Length;
    h.b := lambda() => do s := "cccc"; return s.Length; end;
    yield return s.Length;
    s := "bbbb";
    yield return h.a();
    yield return 7;
  end Gen;
  public static method Main()
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 200 do
      for var v in Program.Gen(h, i) do
        total := total + v;
        if i mod 2 = 0 and v > 3 then break; end if;
      end for;
      total := total + h.a() + h.b() + h.a();
      h.b := lambda() => 2;
      total := total + h.a();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "5100\n");
}

// ROW 3 - the abandonment is a `return` out of the `for`.
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(iterator_abandoned_written_capture_cell_leak_9822,
           return_out_of_for_spec_28_9_29_7) {
    const std::string source = R"BZL(
module M;
import System;
public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;
public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var s := "a" + n.ToString();
    h.fn := lambda() => s.Length;
    yield return s.Length;
    s := "bbbb" + n.ToString();
    yield return h.fn();
    yield return 7;
  end Gen;
  public static method First(h: Holder, n: int): int
    for var v in Program.Gen(h, n) do
      if v > 3 then return v; end if;
    end for;
    return -1;
  end First;
  public static method Main()
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 200 do
      total := total + Program.First(h, i);
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "1980\n");
}

// ROW 4 - the abandonment is an exception thrown by the loop body, caught outside; the lambda is called after.
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(iterator_abandoned_written_capture_cell_leak_9822,
           loop_body_throws_spec_28_9_29_7) {
    const std::string source = R"BZL(
module M;
import System;
public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;
public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var s := "a" + n.ToString();
    h.fn := lambda() => s.Length;
    yield return s.Length;
    s := "bbbb" + n.ToString();
    yield return h.fn();
    yield return 7;
  end Gen;
  public static method Main()
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 200 do
      try
        for var v in Program.Gen(h, i) do
          total := total + v;
          if v > 3 then throw new Exception("x"); end if;
        end for;
      catch
        Exception => total := total + 1;
      end;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "2470\n");
}

// ROW 5 - the int twin: a written int local's cell (counted since #4509).
// RED on r30-c1: 800 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(iterator_abandoned_written_capture_cell_leak_9822,
           int_local_break_spec_27_5_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;
public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var k := n;
    h.fn := lambda() => k;
    yield return k;
    k := k + 100;
    yield return h.fn();
    yield return 7;
  end Gen;
  public static method Main()
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 200 do
      for var v in Program.Gen(h, i) do
        total := total + v;
        if v > 3 then break; end if;
      end for;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "40606\n");
}

// ROW 6 - the async-iterator twin (`await for` ... `break`).
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(iterator_abandoned_written_capture_cell_leak_9822,
           async_iterator_break_spec_27_5_28_9) {
    const std::string source = R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;
public class It
  public static async method Gen(h: Holder, n: int): IAsyncEnumerable<int>
    var s := "a" + n.ToString();
    h.fn := lambda() => s.Length;
    yield return s.Length;
    s := "bbbb" + n.ToString();
    yield return h.fn();
    yield return 7;
  end Gen;
end It;
public class Program
  public static async method Main(): Task<int>
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 200 do
      await for var v in It.Gen(h, i) do
        total := total + v;
        if v > 3 then break; end if;
      end;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "2270\n");
}

// CONTROL 1 (green on r30-c1) - the capture site is never reached on the path, so the holder's frame field is null at the abandonment and nothing may be released. (Dispose rebinds a null holder to the pre-boxing storage, whose address is not a cell: a replay that read the holder through its alloca freed that stack address - ASan bad-free.)
BEZEL_TEST(iterator_abandoned_written_capture_cell_leak_9822,
           control_capture_site_not_reached_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;
public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var s := "a";
    if n < 0 then
      h.fn := lambda() => s.Length;
    end if;
    s := "bbbb";
    yield return s.Length;
    yield return 7;
    yield return 8;
  end Gen;
  public static method Main()
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 200 do
      for var v in Program.Gen(h, i) do
        total := total + v;
        if v > 3 then break; end if;
      end for;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "800\n");
}

// CONTROL 2 (green on r30-c1) - the iterator body itself throws after the capture and the write: the throw edge parks the iterator done (#3531), Dispose replays nothing, and the frame's reference is dropped once.
BEZEL_TEST(iterator_abandoned_written_capture_cell_leak_9822,
           control_iterator_throws_spec_28_9_29_7) {
    const std::string source = R"BZL(
module M;
import System;
public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;
public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var s := "a" + n.ToString();
    h.fn := lambda() => s.Length;
    yield return s.Length;
    s := "bbbb" + n.ToString();
    if n >= 0 then throw new Exception("boom"); end if;
    yield return h.fn();
  end Gen;
  public static method Main()
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 200 do
      try
        for var v in Program.Gen(h, i) do
          total := total + v;
        end for;
      catch
        Exception => total := total + 1;
      end;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "2180\n");
}
