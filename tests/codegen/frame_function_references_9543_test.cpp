// #9543 step F2 (§28.9, v0.366): the function values a state-machine frame owns.
//
// §28.9: a function value is released once, when its last holder lets go. The
// frame of an async method (§30.1) or of an iterator (§29.3) is such a holder:
// of its function-typed parameters for its whole life (§28.14, frame
// residence), and of the body's own function values while it is suspended
// (§29.7: an abandoned enumeration is disposed "as if the body had exited at
// the suspension point").
//
// Every program runs 200 rounds under AddressSanitizer and LeakSanitizer
// (runAotChecked) and prints a value computed by calling the functions, so a
// frame that lets go too early is a use-after-free and one that lets go too
// late is a counted leak. Each row is red on 5fc50384b; the row's comment says
// how.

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

// ---------------------------------------------------------------------------
// Parameters: a `p: T` whose T is a function type is held like a
// function-typed parameter (§14.1, §28.14).
// ---------------------------------------------------------------------------

// #9079, the issue's program. Base: "attempting double-free" (the async
// iterator's frame took no reference).
BEZEL_TEST(frame_function_references_9543,
           async_iterator_holds_type_parameter_at_function_type_spec_28_14) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class Program
  public static async method M<T>(p: T): IAsyncEnumerable<int>
    var r := lambda(): int => do var y := p; return 1; end;
    yield return r();
  end M;
  public static async method Run(): Task<int>
    var t := 0;
    for var j in 0..<200 do
      using var source := Program.M<() -> string>(lambda(): string => "k");
      await using var en := source.GetAsyncEnumerator(CancellationToken.None);
      while await en.MoveNextAsync() do
        t := t + en.Current;
      end;
    end;
    return t;
  end Run;
  public static method Main(): int
    Console.WriteLine(Program.Run().Result);
    return 0;
  end Main;
end Program;
)", "200\n");
}

// The async method twin: the task outlives the argument and is awaited after a
// real suspension. Base: heap-use-after-free in the callback.
BEZEL_TEST(frame_function_references_9543,
           async_method_holds_type_parameter_at_function_type_spec_28_14) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  static method Fill(out g: () -> int, i: int)
    g := lambda() => i + 7;
  end Fill;
  static async method L<T>(p: T, use: (T) -> int): Task<int>
    await Task.Delay(1);
    return use(p);
  end L;
  static async method Run(n: int): Task<int>
    var t := 0;
    var k := L<() -> int>(Mk(n), lambda(q: () -> int): int => q());
    await Task.Delay(1);
    t := t + await k;
    return t;
  end Run;
  public static async method Main(): Task<int>
    var sum := 0;
    for var i in 0..<200 do sum := sum + await Run(i); end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)", "20100\n");
}

// ---------------------------------------------------------------------------
// The two fields of a captured local, one for its value and one for its capture
// cell (§27.5), and what a suspension puts in them.
// ---------------------------------------------------------------------------

// The enumeration stops before the capture site has run, and the `finally` reads
// the captured local (§29.7). Base: SEGV in CloneDispose, which read the local's
// value as a cell address.
BEZEL_TEST(frame_function_references_9543,
           iterator_abandoned_before_the_capture_site_spec_29_7) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Holder
  public F: (() -> int)?;
  public constructor() end constructor;
  destructor Program.Total := Program.Total + F!(); end destructor;
end Holder;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  static method Fill(out g: () -> int, i: int)
    g := lambda() => i + 7;
  end Fill;
  public static Total: int := 0;
  static method Gen(n: int): IEnumerable<int>
    var x := n;
    try
      yield return 1;
      var g := lambda() => x + 1;
      yield return g();
    finally
      Total := Total + x;
    end;
  end Gen;
  static method Run(n: int): int
    var t := 0;
    for var v in Gen(n) do t := t + v; break; end for;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); Console.WriteLine(Total);
    return 0;
  end Main;
end Program;
)", "200\n19900\n");
}

// The async twin. Base: SEGV in Dispose.
BEZEL_TEST(frame_function_references_9543,
           async_iterator_abandoned_before_the_capture_site_spec_29_7) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Holder
  public F: (() -> int)?;
  public constructor() end constructor;
  destructor Program.Total := Program.Total + F!(); end destructor;
end Holder;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  static method Fill(out g: () -> int, i: int)
    g := lambda() => i + 7;
  end Fill;
  public static Total: int := 0;
  static async method Gen(n: int): IAsyncEnumerable<int>
    var x := n;
    try
      yield return 1;
      var g := lambda() => x + 1;
      yield return g();
    finally
      Total := Total + x;
    end;
  end Gen;
  static async method Run(n: int): Task<int>
    var t := 0;
    await for var v in Gen(n) do t := t + v; break; end for;
    return t;
  end Run;
  public static async method Main(): Task<int>
    var sum := 0;
    for var i in 0..<200 do sum := sum + await Run(i); end for;
    Console.WriteLine(sum); Console.WriteLine(Total);
    return 0;
  end Main;
end Program;
)", "200\n19900\n");
}

// The same for a `using var` that the teardown disposes. Base: SEGV.
BEZEL_TEST(frame_function_references_9543,
           using_var_abandoned_before_the_capture_site_spec_29_7) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
public class Cell
  public static Dead: int := 0;
  public V: int;
  public constructor(v: int) V := v; end constructor;
  destructor Cell.Dead := Cell.Dead + 1; end destructor;
end Cell;
public class Program
  static method Gen(n: int): IEnumerable<int>
    using var c := new Cell(n);
    yield return 1;
    var f: () -> int := lambda() => c.V;
    yield return f();
    yield return f() + c.V;
  end Gen;
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do
      for var v in Gen(i) do t := t + v; break; end for;
    end for;
    Console.WriteLine(t); Console.WriteLine(Cell.Dead);
    return 0;
  end Main;
end Program;
)", "200\n200\n");
}

// The operand of the `yield return` replaces the local through a `ref` (§22.3),
// and the body calls it after the resume. Base: heap-use-after-free, the frame
// kept the value from before the operand.
BEZEL_TEST(frame_function_references_9543,
           yield_operand_assigns_a_function_local_spec_29_3) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  static method Fill(out g: () -> int, i: int)
    g := lambda() => i + 7;
  end Fill;
  static method Sw(ref g: () -> int, n: int): int
    g := Mk(n + 5); return g();
  end Sw;
  static method Gen(n: int): IEnumerable<int>
    var f := Mk(n);
    yield return Sw(ref f, n);
    yield return f();
  end Gen;
  static method Run(n: int): int
    var t := 0;
    for var v in Gen(n) do t := t + v; end for;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)", "42200\n");
}

// ---------------------------------------------------------------------------
// Disposal of a suspended frame (§29.7).
// ---------------------------------------------------------------------------

// The consumer leaves after the first element (§29.7). Base: the closure and
// its environment leaked, 14400 bytes in 400 allocations.
BEZEL_TEST(frame_function_references_9543,
           abandoned_enumeration_releases_a_function_local_spec_29_7) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Gen(n: int): IEnumerable<int>
    var f := lambda(x: int) => x + n;
    yield return f(1);
    yield return f(2);
  end Gen;
  static method Run(n: int): int
    var t := 0;
    for var v in Gen(n) do t := t + v; break; end for;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)", "20100\n");
}

// Abandoned in the second pass of a loop: the first pass released its own
// local. Base: 16000 bytes in 400 allocations.
BEZEL_TEST(frame_function_references_9543,
           abandoned_in_a_later_loop_pass_releases_one_function_spec_28_9) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Gen(n: int): IEnumerable<int>
    for var i in 0..<3 do
      var f := lambda(x: int) => x + i + n;
      yield return f(1);
      yield return f(2);
    end;
  end Gen;
  static method Run(n: int): int
    var t := 0;
    var seen := 0;
    for var v in Gen(n) do
      t := t + v; seen := seen + 1;
      if seen = 3 then break; end;
    end for;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)", "60700\n");
}

// #9090 (b): the parameter hold, and a closure that captured the parameter.
// Base: 31200 bytes in 1200 allocations.
BEZEL_TEST(frame_function_references_9543,
           abandoned_enumeration_releases_a_captured_parameter_spec_28_14) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  static method Gen(p: () -> int): IEnumerable<int>
    var r := lambda() => p() + 1;
    yield return r();
    yield return r();
  end Gen;
  static method Run(n: int): int
    var t := 0;
    for var v in Gen(Mk(n)) do t := t + v; break; end for;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)", "20300\n");
}

// The `finally` that the disposal runs calls the local directly and through
// the closure that captured it; the frame lets go of both afterwards. Base:
// 31200 bytes in 1200 allocations.
BEZEL_TEST(frame_function_references_9543,
           replayed_finally_calls_a_captured_function_local_spec_29_7) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  public static Total: int := 0;
  static method Gen(n: int): IEnumerable<int>
    var f := Mk(n);
    var g := lambda() => f() + 1;
    try
      yield return g();
      yield return g();
    finally
      Total := Total + f() + g();
    end;
  end Gen;
  static method Run(n: int): int
    var t := 0;
    for var v in Gen(n) do t := t + v; break; end for;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); Console.WriteLine(Total);
    return 0;
  end Main;
end Program;
)", "20300\n40400\n");
}

// The replayed `finally` assigns the frame's local and declares its own.
// Base: 30400 bytes in 1200 allocations.
BEZEL_TEST(frame_function_references_9543,
           replayed_finally_replaces_and_declares_functions_spec_29_7) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  public static Total: int := 0;
  static method Gen(n: int): IEnumerable<int>
    var f := Mk(n);
    try
      yield return f();
      yield return f();
    finally
      var g := Mk(n);
      f := Mk(n + 1);
      Total := Total + f() + g() + Mk(3)();
    end;
  end Gen;
  static method Run(n: int): int
    var t := 0;
    for var v in Gen(n) do t := t + v; break; end for;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); Console.WriteLine(Total);
    return 0;
  end Main;
end Program;
)", "20100\n41200\n");
}

// The replayed `finally` throws: the exception leaves the disposal after the
// frame gave back what it owns. Base: 26400 bytes in 1000 allocations, the
// frame itself included.
BEZEL_TEST(frame_function_references_9543,
           throwing_finally_still_releases_the_frame_spec_29_7) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  public static Total: int := 0;
  static method Gen(n: int): IEnumerable<int>
    var f := Mk(n);
    try
      yield return f();
      yield return f();
    finally
      Total := Total + 1;
      if n >= 0 then throw new Exception("fin"); end;
    end;
  end Gen;
  static method Once(n: int): int
    var t := 0;
    for var v in Gen(n) do t := t + v; break; end for;
    return t;
  end Once;
  static method Run(n: int): int
    var t := 0;
    try
      t := t + Once(n);
    catch
      x: Exception => t := t + 1000;
    end try;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); Console.WriteLine(Total);
    return 0;
  end Main;
end Program;
)", "200000\n200\n");
}

// The replayed `finally` cannot complete normally. Base: the compiler emitted
// malformed IR (code after the `throw`).
BEZEL_TEST(frame_function_references_9543,
           finally_that_always_throws_can_be_replayed_spec_29_7) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  public static Total: int := 0;
  static method Gen(n: int): IEnumerable<int>
    var f := Mk(n);
    try
      yield return f();
      yield return f();
    finally
      Total := Total + 1;
      var h := Mk(n);
      throw new Exception("fin" + h().ToString());
    end;
  end Gen;
  static method Once(n: int): int
    var t := 0;
    for var v in Gen(n) do t := t + v; break; end for;
    return t;
  end Once;
  static method Run(n: int): int
    var t := 0;
    try
      t := t + Once(n);
    catch
      x: Exception => t := t + 1000;
    end try;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); Console.WriteLine(Total);
    return 0;
  end Main;
end Program;
)", "200000\n200\n");
}

// The async iterator, with a captured local written after the capture. Base:
// 32800 bytes in 1200 allocations.
BEZEL_TEST(frame_function_references_9543,
           abandoned_async_enumeration_releases_a_written_capture_spec_30_7) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  static async method Gen(n: int): IAsyncEnumerable<int>
    var f := Mk(n);
    var g := lambda() => do f := Mk(n + 1); return f(); end;
    yield return g();
    yield return g();
  end Gen;
  static async method Run(n: int): Task<int>
    var t := 0;
    await for var v in Gen(n) do t := t + v; break; end for;
    return t;
  end Run;
  public static async method Main(): Task<int>
    var sum := 0;
    for var i in 0..<200 do sum := sum + await Run(i); end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)", "20300\n");
}

}  // namespace
