// fix #10930 (§27.5 / §30.7, v0.366): a `for` variable that a lambda captures has
// two fields in a state-machine frame: a pointer-wide one for its capture cell
// and one of its own type for its value.
//
// THE RULES.
//   §27.5: "Captured variables are heap-allocated in a closure object".
//   §30: an async method's body "suspends and resumes at each `await`"; §29.3 is
//     the same for `yield return`. The variable keeps its value across both.
//
// THE DEFECT. `await for` suspends before each element, so before its body has
// made the cell. Its variable was mapped to the cell's field, so a value wider
// than a pointer overwrote the fields that follow at every suspension.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The checked leg ran, the program exited 0 with exactly `out`, and no
// sanitizer reported anything (a report makes `ran` false).
void expectClean(const std::string& source, const std::string& out) {
    const JitResult r = runAotChecked(source);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    for (const auto& d : r.diagnostics.diagnostics())
        BEZEL_EXPECT_TRUE(d.message.find("Sanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// #10930, the issue's program. Base: prints both lines, then SIGSEGV.
BEZEL_TEST(for_variable_frame_field_10930, issue_program_captured_await_for_record_spec_27_5) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public record Two(A: string, B: string, N: int);
public class C
  static async method Gn(): IAsyncEnumerable<Two>
    yield return new Two("abc", "d", 4);
    await Task.Delay(1);
    yield return new Two("abc", "d", 4);
  end Gn;
  public static async method Main(): Task<int>
    await for var b in Gn() do
      var f := lambda(): int => b.A.Length + b.N;
      Console.WriteLine(f());
    end;
    return 0;
  end Main;
end C;
)", "7\n7\n");
}

// The body suspends before the lambda exists. Base: SEGV.
BEZEL_TEST(for_variable_frame_field_10930, record_captured_after_an_await_in_the_body_spec_30_7) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public record I5(A: long, B: long, C: long, N: int);
public class C
  static async method Gn(): IAsyncEnumerable<I5>
    for var k in 0..<2 do
      await Task.Delay(0);
      yield return new I5(1L, 2L, 3L, 4 + k);
    end;
  end Gn;
  static async method Run(): Task<int>
    var t := 0;
    var guard1 := "g" + "1";
    await for var b in C.Gn() do
      await Task.Delay(0);
      var f := lambda(): int => (b.A + b.C).ToString().Length + b.N;
      t := t + f();
      t := t + guard1.Length;
    end;
    return t + guard1.Length;
  end Run;
  public static method Main(): int
    var s := 0;
    for var r in 0..<20 do
      s := s + C.Run().Result;
    end;
    Console.WriteLine(s);
    return 0;
  end Main;
end C;
)", "340\n");
}

// 12 bytes in an 8-byte field, in the frame of an async iterator. Base: SEGV.
BEZEL_TEST(for_variable_frame_field_10930, twelve_byte_record_in_an_async_iterator_spec_29_3) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public record I3(A: int, B: int, N: int);
public class C
  static async method Gn(): IAsyncEnumerable<I3>
    for var k in 0..<2 do
      await Task.Delay(0);
      yield return new I3(1, 2, 4 + k);
    end;
  end Gn;
  static async method Host(): IAsyncEnumerable<int>
    var guard1 := "g" + "1";
    await for var b in C.Gn() do
      yield return guard1.Length;
      var f := lambda(): int => b.A + b.B + b.N;
      yield return f();
    end;
  end Host;
  static async method Run(): Task<int>
    var t := 0;
    await for var x in C.Host() do
      t := t * 3 + x;
      
    end;
    return t;
  end Run;
  public static method Main(): int
    var s := 0;
    for var r in 0..<20 do
      s := s + C.Run().Result;
    end;
    Console.WriteLine(s);
    return 0;
  end Main;
end C;
)", "2620\n");
}

}  // namespace
