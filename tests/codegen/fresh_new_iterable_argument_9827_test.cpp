// Codegen -- spec section 28.3 *Unbound owned temporaries* (an unbound owned
// temporary used by a borrowing operation is "disposed at the end of the full
// expression in which it is produced"), section 28.2 (disposed exactly once)
// and section 29.11 (the vtable-backed enumerator a user `IEnumerable<T>` class
// is wrapped in at an `IEnumerable<T>` formal), v0.360; issue 9827: a FRESH
// `new` / owned-call user `IEnumerable<T>` class passed to an `IEnumerable<T>`
// parameter was freed BEFORE the callee's stdlib section 5 terminal read it.
//
// The argument path wraps the class instance in a section 29.11 wrapper that
// owns the source, and registers that wrapper's own slot-1 Dispose at scope end
// (normal and unwind edges). The #993 / #1019 owned-temporary entry was then
// registered ON TOP of it, over the same pointer: the wrapper was disposed a
// second time, through the class-instance path (vtable slot 2, which on a
// wrapper is MoveNext) and ahead of the scope-end entry, so the callee read a
// freed 32 B frame. The bound-local twin (`var q := new TSource(); Run(q)`)
// was always clean.
//
// Every row goes through runAotChecked (ASan + LSan; `internal:` fatal) and
// loops 200 times. `TSource` yields 1, 2, 3, 4, so `Count()` is 4 and the
// loop's total is 800.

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

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const std::string text = diagnosticText(r);
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("internal:") == std::string::npos);
}

// `members` are the Program members; `stmt` is the expression whose value the
// 200-iteration loop adds to `total`.
std::string program(const std::string& members, const std::string& stmt) {
    return R"BZL(
module Conf;
public class TEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i;
end TEnum;
public class TSource: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;
end TSource;
public class Program
  public static method Run(v: IEnumerable<int>): int
    return v.Count();
  end Run;
)BZL" + members + R"BZL(
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      total := total + )BZL" + stmt + R"BZL(;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
}

}  // namespace

// The issue's repro, spelled as the issue spells it: a fresh `new` at an
// `IEnumerable<int>` formal. Red on the base: heap-use-after-free of the
// 32 B wrapper in `main`.
BEZEL_TEST(fresh_new_iterable_argument_9827,
           issue_repro_new_at_iterable_formal_28_3_unbound_temporary) {
    expectClean(runAotChecked(program("", "Run(new TSource())")), "800\n");
}

// An owned-call result is the same fresh producer (section 28.3 row 1).
BEZEL_TEST(fresh_new_iterable_argument_9827,
           owned_call_result_at_iterable_formal_28_3_unbound_temporary) {
    expectClean(runAotChecked(program(
        "  public static method Make(): owned TSource\n"
        "    return new TSource();\n"
        "  end Make;\n",
        "Run(Make())")), "800\n");
}

// A nested call: the callee forwards its borrowed parameter to a second callee.
BEZEL_TEST(fresh_new_iterable_argument_9827,
           nested_forwarding_callee_28_3_unbound_temporary) {
    expectClean(runAotChecked(program(
        "  public static method Wrap(s: IEnumerable<int>): int\n"
        "    return Run(s);\n"
        "  end Wrap;\n",
        "Wrap(new TSource())")), "800\n");
}

// Two fresh arguments in one call: each wrapper is disposed exactly once.
BEZEL_TEST(fresh_new_iterable_argument_9827,
           two_fresh_arguments_in_one_call_28_3_unbound_temporary) {
    expectClean(runAotChecked(program(
        "  public static method Two(a: IEnumerable<int>, b: IEnumerable<int>): int\n"
        "    return a.Count() + b.Count();\n"
        "  end Two;\n",
        "Two(new TSource(), new TSource())")), "1600\n");
}

// The callee reads the parameter and then throws: the unwind edge disposes the
// wrapper once (section 28.2); the catch arm swallows, so the total is 0.
BEZEL_TEST(fresh_new_iterable_argument_9827,
           callee_throws_after_reading_28_3_unbound_temporary) {
    expectClean(runAotChecked(program(
        "  public static method Late(v: IEnumerable<int>): int\n"
        "    var c := v.Count();\n"
        "    throw new InvalidOperationException(\"late\");\n"
        "  end Late;\n"
        "  public static method Note()\n"
        "  end Note;\n"
        "  public static method Try(): int\n"
        "    var r := 0;\n"
        "    try\n"
        "      r := Late(new TSource());\n"
        "    catch\n"
        "      InvalidOperationException => Note(),\n"
        "    end try;\n"
        "    return r;\n"
        "  end Try;\n",
        "Try()")), "0\n");
}

// A LATER argument throws: the wrapper built for the earlier fresh argument
// is disposed once on the unwind edge.
BEZEL_TEST(fresh_new_iterable_argument_9827,
           later_argument_throws_28_3_unbound_temporary) {
    expectClean(runAotChecked(program(
        "  public static method Boom(): int\n"
        "    throw new InvalidOperationException(\"late\");\n"
        "  end Boom;\n"
        "  public static method Two(a: IEnumerable<int>, b: int): int\n"
        "    return a.Count() + b;\n"
        "  end Two;\n"
        "  public static method Note()\n"
        "  end Note;\n"
        "  public static method Try(): int\n"
        "    var r := 0;\n"
        "    try\n"
        "      r := Two(new TSource(), Boom());\n"
        "    catch\n"
        "      InvalidOperationException => Note(),\n"
        "    end try;\n"
        "    return r;\n"
        "  end Try;\n",
        "Try()")), "0\n");
}

// Boundary control (green on the base, named in the commit body): the
// bound-local twin. Its binder owns the instance; the wrapper is the only
// temporary. A fix that stopped disposing the wrapper for every argument
// (not only a fresh one) would leak the wrapper frame here.
BEZEL_TEST(fresh_new_iterable_argument_9827,
           control_bound_local_twin_28_3_borrow) {
    expectClean(runAotChecked(program(
        "  public static method Pick(): int\n"
        "    var q := new TSource();\n"
        "    return Run(q);\n"
        "  end Pick;\n",
        "Pick()")), "800\n");
}
