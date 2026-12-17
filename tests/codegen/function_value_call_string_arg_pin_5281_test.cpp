// Regression tests for #5281 (narrow): the borrowed-string-argument pin of a
// call through a FUNCTION VALUE (a lambda, a method reference, a
// function-typed parameter).
//
// TWO DEFECTS, one call site (emitClosureCall's argument loop):
//
//   (a) a +1 PRODUCER LOCAL argument was not pinned (#5441 skipped it, on the
//       grounds that the local's scope-end release covers the borrow). The
//       scope-end release is not the only release the local can meet while
//       the call runs: a closure the callee invokes may ASSIGN the local, and
//       the assignment releases the value the callee's parameter is still
//       reading. Heap-use-after-free on the read of the parameter. The direct
//       call of the same method is clean: #5244's pin covers a named local
//       whether or not it is a producer local.
//
//   (b) the pins the call DID take were never dropped when the callee threw:
//       the exception-edge cleanup block was built and then un-installed
//       before the pending-exception check that branches to it, so it had no
//       predecessor. One string leaked per throwing call.
//
// (b) is #5281's shape 1 for this callee form; (a) without (b) would trade
// the use-after-free for that leak (the CONTROL row).
//
// Every numbered row is RED on the parent commit (and on r30-c1 before it)
// and green with the fix. The CONTROL row is green on both and red under the
// half fix named in its comment.
//
// Spec: §4.6 ("`string` is runtime-managed: its memory is reclaimed
// automatically"), §28.9 (runtime-managed types: the lifetime "is managed by
// the runtime without user involvement" -- so no program a user can write
// may leave a `string` parameter reading a freed value), §28.3
// *Exception-path discharge* ("Exceptions therefore do not produce leaks"),
// v0.361. Every row is looped 200x (a one-shot leak is invisible to LSan).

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

// THE ORACLE: the program ran, printed exactly `out`, LSan counted zero leaked
// allocations, and there is no sanitizer report of any kind (a use-after-free
// or an over-release abort fails the row through `exitCode` / the report text).
void expectClean(const JitResult& r, const char* out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        diagnosticText(r), leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("over-release") == std::string::npos);
}

}  // namespace

// 1 -- the minimal repro: a LAMBDA callee invokes a closure that assigns the
// caller's local, then reads its own parameter. The local is a +1 producer
// local, the one argument spelling the function-value call did not pin.
// Base: heap-use-after-free on the read of `p`.
BEZEL_TEST(function_value_call_string_arg_pin_5281,
           lambda_callee_parameter_read_after_closure_reassigns_callers_local_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  public static method Main(): int
    var n := 0;
    var g: (string, () -> int) -> int := lambda(p: string, f: () -> int) => do
      var z := f();
      return z + p.Length;
    end;
    for var k in 0..<200 do
      var s := $"t{k}";
      var kill: () -> int := lambda() => do s := "new"; return 0; end;
      n := n + g(s, kill) + s.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=1290\n");
}

// 2 -- the same through a METHOD REFERENCE held in a function-typed local.
// The direct call `G.Go(s, kill)` is clean on the base (the #5244 pin); the
// reference to the very same method was not. Base: heap-use-after-free.
BEZEL_TEST(function_value_call_string_arg_pin_5281,
           method_reference_callee_parameter_read_after_closure_reassigns_callers_local_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class G
  public static method Go(p: string, f: () -> int): int
    var z := f();
    return z + p.Length;
  end Go;
end G;
public class Program
  public static method Main(): int
    var n := 0;
    var g: (string, () -> int) -> int := G.Go;
    for var k in 0..<200 do
      var s := $"t{k}";
      var kill: () -> int := lambda() => do s := "new"; return 0; end;
      n := n + g(s, kill) + s.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=1290\n");
}

// 3 -- the callee is a function-typed PARAMETER of the caller. Base:
// heap-use-after-free.
BEZEL_TEST(function_value_call_string_arg_pin_5281,
           function_typed_parameter_callee_parameter_read_after_closure_reassigns_callers_local_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  public static method Via(g: (string, () -> int) -> int, k: int): int
    var s := $"v{k}";
    var kill: () -> int := lambda() => do s := "new"; return 0; end;
    return g(s, kill) + s.Length;
  end Via;
  public static method Main(): int
    var n := 0;
    var g: (string, () -> int) -> int := lambda(p: string, f: () -> int) => do
      var z := f();
      return z + p.Length;
    end;
    for var k in 0..<200 do
      n := n + Program.Via(g, k);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=1290\n");
}

// 4 -- the callee THROWS. The argument is the caller's own parameter, which
// the function-value call pinned on the base already; the pin was not dropped
// on the exception edge. Base: 7290 byte(s) leaked in 400 allocation(s).
BEZEL_TEST(function_value_call_string_arg_pin_5281,
           callee_throws_argument_is_the_callers_own_parameter_spec_28_3) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  public static method Run(g: (string) -> int, q: string): int
    var n := 0;
    try
      n := n + g(q);
    catch ArgumentException => do
      n := n + 1;
    end
    end try;
    return n + q.Length;
  end Run;
  public static method Main(): int
    var n := 0;
    var g: (string) -> int := lambda(p: string) => do
      if p.Length > 1 then
        throw new ArgumentException("x");
      end;
      return p.Length;
    end;
    for var k in 0..<200 do
      n := n + Program.Run(g, $"t{k}");
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}

// 5 -- the callee throws and the argument is a +1 producer written in place
// (a concatenation, an interpolation): the call owns that reference and
// dropped it on the normal edge only. Base: 14580 byte(s) leaked in 800
// allocation(s).
BEZEL_TEST(function_value_call_string_arg_pin_5281,
           callee_throws_arguments_are_direct_producers_spec_28_3) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  public static method Main(): int
    var n := 0;
    var g: (string) -> int := lambda(p: string) => do
      if p.Length > 1 then
        throw new ArgumentException("x");
      end;
      return p.Length;
    end;
    for var k in 0..<200 do
      try
        n := n + g("q" + k.ToString());
      catch ArgumentException => do
        n := n + 1;
      end
      end try;
      try
        n := n + g($"t{k}");
      catch ArgumentException => do
        n := n + 1;
      end
      end try;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=400\n");
}

// 6 -- both halves at once: a closure reassigns the caller's producer local,
// then the callee throws with its parameter in the message. Base:
// heap-use-after-free. With the pin and WITHOUT the exception-edge release
// (measured on an intermediate build): 7290 byte(s) leaked in 400
// allocation(s).
BEZEL_TEST(function_value_call_string_arg_pin_5281,
           callee_throws_after_a_closure_reassigns_the_callers_local_spec_28_3) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  public static method Main(): int
    var n := 0;
    var g: (string, () -> int) -> int := lambda(p: string, f: () -> int) => do
      var z := f();
      if p.Length > 1 then
        throw new ArgumentException(p);
      end;
      return z + p.Length;
    end;
    for var k in 0..<200 do
      var s := $"t{k}";
      var kill: () -> int := lambda() => do s := "new"; return 0; end;
      try
        n := n + g(s, kill);
      catch var e: ArgumentException => do
        n := n + e.Message.Length;
      end
      end try;
      n := n + s.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=1290\n");
}

// 7 -- the callee throws; the arguments are a producer local, a lambda
// written in place and a direct producer. The pin cleanup chains onto the
// closure argument's own exception-edge release. Base: 7290 byte(s) leaked in
// 400 allocation(s).
BEZEL_TEST(function_value_call_string_arg_pin_5281,
           callee_throws_string_and_closure_arguments_spec_28_3) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  public static method Main(): int
    var n := 0;
    var g: (string, () -> int, string) -> int := lambda(p: string, f: () -> int, q: string) => do
      var z := f();
      if p.Length + q.Length > 3 then
        throw new ArgumentException("x");
      end;
      return z + p.Length;
    end;
    for var k in 0..<200 do
      var s := $"t{k}";
      var c := k;
      try
        n := n + g(s, lambda() => c + 1, "w" + k.ToString());
      catch ArgumentException => do
        n := n + 1;
      end
      end try;
      n := n + s.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}

// CONTROL (green on the base) -- the callee throws and the argument is a
// producer local, which the base did not pin and therefore did not leak.
// RED under a fix that pins the producer local and leaves the exception edge
// as it was: measured on an intermediate build, 7290 byte(s) leaked in 400
// allocation(s).
BEZEL_TEST(function_value_call_string_arg_pin_5281,
           control_callee_throws_argument_is_a_producer_local_spec_28_3) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  public static method Main(): int
    var n := 0;
    var g: (string) -> int := lambda(p: string) => do
      if p.Length > 1 then
        throw new ArgumentException("x");
      end;
      return p.Length;
    end;
    for var k in 0..<200 do
      var s := $"t{k}";
      try
        n := n + g(s);
      catch ArgumentException => do
        n := n + 1;
      end
      end try;
      n := n + s.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}
