// Cross-module codegen -- spec section 28.3 *Unbound owned temporaries* (an
// unbound owned temporary used by a borrowing operation is "disposed at the end
// of the full expression in which it is produced"), section 28.2 (disposed
// exactly once) and section 29.11 (the vtable-backed enumerator a user
// `IEnumerable<T>` class is wrapped in at an `IEnumerable<T>` formal), v0.360;
// issue 9852: the IMPORTED-callee twin of #9827. A FRESH `new` / owned-call user
// `IEnumerable<T>` class passed to an `IEnumerable<T>` parameter of an IMPORTED
// method was freed BEFORE the callee's stdlib section 5 terminal read it.
//
// The imported-callee argument arm (LlvmBackend_Calls2.cpp) wraps the class
// instance in a section 29.11 wrapper that owns the source and registers the
// wrapper's own Dispose at scope end, then registered the #5268 fresh-temporary
// entry on top of it over the same pointer: the wrapper was disposed a second
// time through the class-instance path and ahead of the scope-end entry, so the
// callee read a freed 32 B frame.
//
// Every row goes through runAotModulesChecked (generated-code ASan + LSan) and
// loops 200 times. `TSource` yields 1, 2, 3, 4, so `Count()` is 4 and the
// loop's total is 800.

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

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

const char* kLib = R"BZL(module Lib;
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
  public method Size(): int
    return 4;
  end Size;
end TSource;
public class Box
  public total: int := 0;
  public constructor() end constructor;
  public method Take(v: IEnumerable<int>): int
    return v.Count();
  end Take;
end Box;
public class Runner
  public static method Run(v: IEnumerable<int>): int
    return v.Count();
  end Run;
  public static method RunConcrete(s: TSource): int
    return s.Size();
  end RunConcrete;
  public static method Two(a: IEnumerable<int>, b: IEnumerable<int>): int
    return a.Count() + b.Count();
  end Two;
  public static method Late(v: IEnumerable<int>): int
    var c := v.Count();
    throw new InvalidOperationException("late");
  end Late;
  public static method Make(): owned TSource
    return new TSource();
  end Make;
end Runner;
)BZL";

// `members` are extra Program members; `stmt` is the expression whose value the
// 200-iteration loop adds to `total`.
std::string app(const std::string& members, const std::string& stmt) {
    return R"BZL(module Conf;
import Lib;
public class LocalEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i;
end LocalEnum;
public class LocalSrc: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new LocalEnum();
  end GetEnumerator;
end LocalSrc;
public class Program
)BZL" + members + R"BZL(
  public static method Note()
  end Note;
  public static method Main()
    var total := 0;
    var box := new Box();
    for var i in 0..<200 do
      total := total + )BZL" + stmt + R"BZL(;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
}

JitResult run(const std::string& members, const std::string& stmt) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLib});
    mods.push_back({"Conf", app(members, stmt)});
    return runAotModulesChecked(std::move(mods), "Conf");
}

}  // namespace

// The issue's repro: a fresh imported-class `new` at an imported static
// method's `IEnumerable<int>` formal. Red on the base: heap-use-after-free of
// the 32 B wrapper in `main`.
BEZEL_TEST(imported_fresh_enumerable_arg_9852,
           issue_repro_new_imported_class_at_imported_iterable_formal_28_3) {
    expectClean(run("", "Runner.Run(new TSource())"), "800\n");
}

// An entry-module class (not imported) at the imported formal.
BEZEL_TEST(imported_fresh_enumerable_arg_9852,
           new_local_class_at_imported_iterable_formal_28_3) {
    expectClean(run("", "Runner.Run(new LocalSrc())"), "800\n");
}

// An owned-call result is the same fresh producer (section 28.3 row 1).
BEZEL_TEST(imported_fresh_enumerable_arg_9852,
           owned_call_result_at_imported_iterable_formal_28_3) {
    expectClean(run("", "Runner.Run(Runner.Make())"), "800\n");
}

// An imported INSTANCE method's formal.
BEZEL_TEST(imported_fresh_enumerable_arg_9852,
           new_at_imported_instance_method_iterable_formal_28_3) {
    expectClean(run("", "box.Take(new TSource())"), "800\n");
}

// Two fresh arguments in one imported call: each wrapper is disposed once.
BEZEL_TEST(imported_fresh_enumerable_arg_9852,
           two_fresh_arguments_at_imported_callee_28_3) {
    expectClean(run("", "Runner.Two(new TSource(), new LocalSrc())"),
                "1600\n");
}

// The imported callee reads the parameter and then throws: the unwind edge
// disposes the wrapper once (section 28.2); the catch arm swallows.
BEZEL_TEST(imported_fresh_enumerable_arg_9852,
           imported_callee_throws_after_reading_28_3) {
    expectClean(run(
        "  public static method Try(): int\n"
        "    var r := 0;\n"
        "    try\n"
        "      r := Runner.Late(new TSource());\n"
        "    catch\n"
        "      InvalidOperationException => Note(),\n"
        "    end try;\n"
        "    return r;\n"
        "  end Try;\n",
        "Try()"), "0\n");
}

// Boundary control (green on the base): a CONCRETE-class formal is not wrapped,
// so the #5268 registration is the only disposal and must stay in force. A fix
// that dropped it for every fresh argument would leak the `TSource` here.
BEZEL_TEST(imported_fresh_enumerable_arg_9852,
           control_concrete_class_formal_is_not_wrapped_28_3) {
    expectClean(run("", "Runner.RunConcrete(new TSource())"), "800\n");
}
