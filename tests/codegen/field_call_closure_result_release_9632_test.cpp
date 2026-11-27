// Regression tests for issue #9632 — calling a function-typed FIELD whose
// declared result is itself a function type (`var g := b.mk();`) minted a
// 64 B closure cell that nothing released: one cell leaked per call.
//
// THE DEFECT. §27.5 (v0.360) lets a function value be returned, and §28.9
// (v0.360) puts "the heap-allocated closure object that backs" a function
// value under runtime management, so the cell a closure-returning call hands
// back is a +1 the CALLER owns. The recognizer that says "this call hands
// back exactly +1" (`isLambdaClosureReturnCall`, #2714) admitted a call
// through a lambda-typed LOCAL or PARAMETER (and an immediately-invoked
// lambda literal) but DECLINED a FIELD callee (`b.mk()`), though the invoked
// closure's body is the same lambda body either way. The local twin
// (`var mk: () -> (int) -> int := lambda...; var g := mk();`) is clean.
//
// MEASURED on the base (r30-c1 @ 259048406), `bezelc --sanitize=address`,
// 200 iterations of `var g := b.mk();`: 12800 B in 200 allocations (+ 1600 B
// indirect).
//
// ORACLE. `runAotChecked` (ASan over the generated module + LeakSanitizer at
// exit), every row loops 200 times.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}


// The class under test: a function-typed FIELD whose result is a function
// type, plus the closure `inner` a second field's body can hand back shared.
const char* kBox = R"BZL(
module M;
public class Box
  public mk: () -> (int) -> int;
  public constructor()
    mk := lambda(): (int) -> int => lambda(x: int) => x * 7;
  end constructor;
end Box;
public class Program
  public static method Main(): int
    var t := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
)BZL";

std::string program(const std::string& loopStmts, const std::string& tail) {
    return std::string(kBox) + loopStmts + R"BZL(
    end for;
)BZL" + tail + R"BZL(
    return 0;
  end Main;
end Program;
)BZL";
}

}  // namespace

// ROW 1 — the issue's LITERAL repro: the field call's result bound to a
// local; the local's scope-end release (§28.9) discharges the cell.
// RED on the base (12800 B / 200 allocations); GREEN with the fix.
BEZEL_TEST(field_call_closure_result_release_9632,
           issue_repro_field_call_local_binding_is_released_spec_28_9) {
    expectClean(runAotChecked(program(
                    "      var g := b.mk();\n      t := t + g(1);\n",
                    "    Console.WriteLine(t);")),
                0, "1400\n");
}

// ROW 2 — the field call's result DISCARDED (`_ := b.mk();`): §28.3.11
// discharges an unbound temporary at the end of the full expression.
// RED on the base; GREEN with the fix.
BEZEL_TEST(field_call_closure_result_release_9632,
           field_call_result_discarded_is_released_spec_28_9) {
    expectClean(runAotChecked(program(
                    "      _ := b.mk();\n      t := t + 1;\n",
                    "    Console.WriteLine(t);")),
                0, "200\n");
}

// ROW 3 — the field call's result bound, then the local REASSIGNED from a
// second field call: the slot owns the first +1 (released on reassignment)
// and takes the second as its own (§28.9, the #8969 reassignment arm).
// RED on the base; GREEN with the fix.
BEZEL_TEST(field_call_closure_result_release_9632,
           field_call_result_reassigned_local_is_released_spec_28_9) {
    expectClean(runAotChecked(program(
                    "      var g := b.mk();\n      g := b.mk();\n"
                    "      t := t + g(1);\n",
                    "    Console.WriteLine(t);")),
                0, "1400\n");
}

// ROW 4 — the field call inside a METHOD of the class, spelled through
// `this.mk()`; the callee is still a function-typed field.
// RED on the base; GREEN with the fix.
BEZEL_TEST(field_call_closure_result_release_9632,
           field_call_through_this_in_method_is_released_spec_28_9) {
    const std::string src = R"BZL(
module M;
public class Box
  public mk: () -> (int) -> int;
  public constructor()
    mk := lambda(): (int) -> int => lambda(x: int) => x * 7;
  end constructor;
  public method Run(): int
    var g := this.mk();
    return g(1);
  end Run;
end Box;
public class Program
  public static method Main(): int
    var t := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
      t := t + b.Run();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), 0, "1400\n");
}

// ROW 5 — the BOUNDARY CONTROL against over-release: the field's closure
// body hands back a SHARED closure (a captured local that aliases the
// `inner` field, which the program keeps using), so the
// returned reference is a retain the caller owns, never the shared cell's only
// reference. A fix that released something the callee still holds would
// double-free here (the runtime's §28.9 over-release check, or ASan).
// RED on the base only through the leak; it pins the no-over-release side.
BEZEL_TEST(field_call_closure_result_release_9632,
           field_call_returning_shared_closure_is_not_over_released_spec_28_9) {
    const std::string src = R"BZL(
module M;
public class Box
  public inner: (int) -> int;
  public mk: () -> (int) -> int;
  public constructor()
    inner := lambda(x: int) => x * 7;
    var s := inner;
    mk := lambda(): (int) -> int => s;
  end constructor;
end Box;
public class Program
  public static method Main(): int
    var t := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
      var g := b.mk();
      t := t + g(1) + b.inner(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), 0, "2800\n");
}

// ROW 6 — the BOUNDARY CONTROL: the lambda-typed LOCAL twin
// (`var mk := ...; var g := mk();`) is clean on the base and must stay so.
// GREEN on the base and with the fix (pins the boundary, not the bug).
BEZEL_TEST(field_call_closure_result_release_9632,
           local_callee_twin_stays_released_once_spec_28_9) {
    const std::string src = R"BZL(
module M;
public class Program
  public static method Main(): int
    var t := 0;
    var mk: () -> (int) -> int := lambda(): (int) -> int => lambda(x: int) => x * 7;
    for var i in 0 ..< 200 do
      var g := mk();
      t := t + g(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), 0, "1400\n");
}
