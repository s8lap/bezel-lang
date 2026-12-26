// Issue #11378 — `using var e := f;` over a catch binding `f: Exception` freed the
// exception at the end of its scope, and the runtime freed it again after the arm.
//
// §31.1: a catch binding is a borrow of the exception in flight. §37.4: a `using var`
// over a borrow has no disposal obligation, and so has one over a `??` of two borrows.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::runAotChecked;

namespace {

// `body` runs 200 times. An exception that is freed twice makes `Live` negative.
std::string program(const std::string& body) {
    return R"(module M;
import System;
import System.Text;
public class Bad: Exception
  public static Live: int := 0;
  public constructor(n: int) base($"m{n}"); Bad.Live := Bad.Live + 1; end constructor;
  destructor Bad.Live := Bad.Live - 1; end destructor;
end Bad;
public class Program
  static method Pin(s: StringBuilder): int
    var none: StringBuilder? := null;
    using var e := none ?? s;
    return e.Length;
  end Pin;
  static method Run(i: int): int
    )" + body + R"(
  end Run;
  public static method Main(): int
    var n := 0;
    for var i in 0..<200 do n := n + Program.Run(1); end;
    Console.WriteLine($"{n} {Bad.Live}");
    return 0;
  end Main;
end Program;
)";
}

void expectOutput(const std::string& body, const std::string& out) {
    const bezel::test::JitResult r = runAotChecked(program(body));
    if (checkedToolchainSkipped(r)) return;
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

std::string inArm(const std::string& pin) {
    return "try throw new Bad(i); catch var f: Exception => do " + pin +
           " return e.Message.Length; end end try;";
}

}  // namespace

BEZEL_TEST(using_var_over_catch_binding_11378,
           the_exception_is_freed_once_spec_37_4) {
    expectOutput(inArm("using var e := f;"), "400 0\n");
    expectOutput(inArm("using var e := f!;"), "400 0\n");
    expectOutput(inArm("var q: Exception? := null; using var e := q ?? f;"),
                 "400 0\n");
}

BEZEL_TEST(using_var_over_catch_binding_11378,
           a_selected_built_in_borrow_is_not_disposed_spec_37_4) {
    expectOutput("var s := new StringBuilder(); s.Append(\"abc\"); "
                 "return Program.Pin(s) + s.Length;",
                 "1200 0\n");
}
