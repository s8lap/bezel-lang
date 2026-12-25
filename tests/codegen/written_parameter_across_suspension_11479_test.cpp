// fix #11479, #8916 (§27.5, §29.7, §30.1, v0.377): a parameter that the body of an async
// method, an iterator or an async lambda writes, read after a suspension.
//
// THE RULES.
//   §27.5: "Modifications to a captured variable inside the lambda are visible outside,
//     and vice versa": the parameter is one variable, on every path.
//
// THE DEFECT. The frame kept the ARGUMENT, and each resumption stored it into the
// parameter again. A capture that had run hid it, because the cell was in the frame.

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

// The program: `cls`, then `Run(n)` in `members`; it folds `Run(0 .. 11)` over 200 turns.
std::string program(const std::string& cls, const std::string& members,
                    bool async = false) {
    const std::string wait = async ? "await " : "";
    return "module M;\nimport System;\nimport System.Collections.Generic;\n"
           "import System.Threading.Tasks;\n" + cls + R"(
public class C
  public static method Str(n: int): string => n.ToString();
  public static method Fn(n: int): () -> int => lambda(): int => n;
  public static method Ap(f: () -> int): int => f();
  public static method RW(ref x: string, f: () -> int): int
    var k := f(); x := x + "a"; return k * 10 + f();
  end RW;
  public static method RF(ref x: () -> int, f: () -> int): int
    var k := f(); x := C.Fn(k + 1); return k * 10 + f();
  end RF;
)" + members + "\n  public static " + (async ? "async " : "") +
           "method Main(): " + (async ? "Task<int>" : "int") + R"(
    var a := 0;
    for var r in 0..<200 do a := (a * 3 + )" + wait + R"(C.Run(r mod 12)) mod 1000003; end;
    Console.WriteLine(a); return 0;
  end Main;
end C;
)";
}

// The issue's program. Without the fix the write is lost.
BEZEL_TEST(written_parameter_across_suspension_11479, issue_11479_capture_on_a_path_not_taken_spec_27_5) {
    expectClean(program("", R"(  static async method Q(p: int, n: int): Task<int>
    if n > 9999 then n := C.Ap(lambda(): int => p); end;
    p := p + 3;
    await Task.Delay(0);
    return p;
  end Q;
  public static async method Run(n: int): Task<int> return await C.Q(n, n); end Run;)", true), "501352\n");
}

// #8916: no lambda at all. Without the fix the write is lost.
BEZEL_TEST(written_parameter_across_suspension_11479, parameter_no_lambda_captures_async_method_spec_30_1) {
    expectClean(program("", R"(  static async method Q(p: int): Task<int> p := p + 3; await Task.Delay(0); p := p * 2; await Task.Delay(0); return p; end Q;
  public static async method Run(n: int): Task<int> return await C.Q(n); end Run;)", true), "2701\n");
}

// A function type, and a task that ends with an exception between two writes.
// Without the fix: wrong values and a leak.
BEZEL_TEST(written_parameter_across_suspension_11479, function_parameter_async_method_that_throws_spec_30_1) {
    expectClean(program("", R"(  static async method Q(p: () -> int, n: int): Task<int>
    if n > 999 then n := C.Ap(lambda(): int => p()); end;
    p := C.Fn(p() + 1); await Task.Delay(0); if n mod 3 = 1 then throw new InvalidOperationException("e"); end;
    p := C.Fn(p() + 1); await Task.Delay(0); return p();
  end Q;
  static async method Run(n: int): Task<int>
    var s := 0;
    try s := await C.Q(C.Fn(n), n); catch var e: Exception => s := 5; end;
    return s;
  end Run;)", true), "511967\n");
}

// The parameter of an async lambda. Without the fix the write is lost.
BEZEL_TEST(written_parameter_across_suspension_11479, async_lambda_parameter_spec_27_4) {
    expectClean(program("", R"(  public static async method Run(n: int): Task<int>
    var body := async lambda(p: int, m: int): Task<int> => do
      if m > 99 then m := C.Ap(lambda(): int => p); end;
      p := p + 3; await Task.Delay(0); return p;
    end;
    return await body(n, n);
  end Run;)", true), "501352\n");
}

// Each enumeration starts from the argument. Without the fix the write is lost.
BEZEL_TEST(written_parameter_across_suspension_11479, iterator_parameter_enumerated_three_times_spec_29_7) {
    expectClean(program("", R"(  static method It(p: int, n: int): IEnumerable<int>
    if n > 999 then n := C.Ap(lambda(): int => p); end;
    p := p + 1; yield return p; p := p + 1; yield return p;
  end It;
  static method Run(n: int): int
    var e := C.It(n, n); var s := 0;
    for var q in e do s := s * 3 + q; end;
    for var q in e do s := s * 3 + q; break; end;
    for var q in e do s := s * 3 + q; end;
    return s;
  end Run;)"), "927125\n");
}

// The same with a function type. Without the fix: wrong values and a leak.
BEZEL_TEST(written_parameter_across_suspension_11479, iterator_function_parameter_spec_29_7) {
    expectClean(program("", R"(  static method It(p: () -> int, n: int): IEnumerable<int>
    if n > 999 then n := C.Ap(lambda(): int => p()); end;
    p := C.Fn(p() + 1); yield return p(); p := C.Fn(p() + 1); yield return p();
  end It;
  static method Run(n: int): int
    var e := C.It(C.Fn(n), n); var s := 0;
    for var q in e do s := s * 3 + q; end;
    for var q in e do s := s * 3 + q; break; end;
    for var q in e do s := s * 3 + q; end;
    return s;
  end Run;)"), "927125\n");
}

// Without the fix the write is lost.
BEZEL_TEST(written_parameter_across_suspension_11479, async_iterator_parameter_spec_30_7) {
    expectClean(program("", R"(  static async method It(p: int, n: int): IAsyncEnumerable<int>
    if n > 99 then n := C.Ap(lambda(): int => p); end;
    p := p + 3; yield return p; await Task.Delay(0); p := p + 1; yield return p;
  end It;
  public static async method Run(n: int): Task<int>
    var s := 0; await for var q in C.It(n, n) do s := s * 3 + q; end; return s;
  end Run;)", true), "672396\n");
}

}  // namespace
