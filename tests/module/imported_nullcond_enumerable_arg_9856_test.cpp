// Cross-module codegen -- spec section 7.5 (null-conditional access `?.`: the
// receiver is evaluated first; when it is null "nothing to its right in the chain
// is evaluated ... the argument and index expressions ... are not evaluated
// either"), section 29.11 (the vtable-backed enumerator wrapper a user
// `IEnumerable<T>` class or an `Array<T>` is wrapped in at an `IEnumerable<T>`
// formal), section 28.3 *Unbound owned temporaries* and section 28.2 (disposed
// exactly once), v0.360; issue 9856: the `?.` sibling of #9852 and #9827.
//
// The `?.` imported-callee argument loop (LlvmBackend_Calls2.cpp) never wrapped
// an argument at an `IEnumerable<T>` formal (the `.` form does, #5308), so the
// callee received the raw class / array pointer and dispatched through an absent
// vtable: SEGV. The wrapper is minted on the non-null arm only, where the
// argument is evaluated, and its scope-end disposal is null-initialised in the
// function entry so the null-receiver arm reads a null slot.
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
  public constructor() end constructor;
  public method Take(v: IEnumerable<int>): int
    return v.Count();
  end Take;
  public method TakeConcrete(s: TSource): int
    return s.Size();
  end TakeConcrete;
  public method Two(a: IEnumerable<int>, b: IEnumerable<int>): int
    return a.Count() + b.Count();
  end Two;
  public method Late(v: IEnumerable<int>): int
    var c := v.Count();
    throw new InvalidOperationException("late");
  end Late;
end Box;
public class Runner
  public static method Make(): owned TSource
    return new TSource();
  end Make;
end Runner;
)BZL";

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
    var keep: Box? := new Box();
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

// The issue's repro: a fresh imported-class `new` at the `?.` imported method's
// `IEnumerable<int>` formal. Red on the base: SEGV in `Box.Take`.
BEZEL_TEST(imported_nullcond_enumerable_arg_9856,
           issue_repro_new_imported_class_at_nullcond_iterable_formal_7_5) {
    expectClean(run("", "keep?.Take(new TSource())!"), "800\n");
}

// An entry-module class (not imported) at the imported formal.
BEZEL_TEST(imported_nullcond_enumerable_arg_9856,
           new_local_class_at_nullcond_iterable_formal_7_5) {
    expectClean(run("", "keep?.Take(new LocalSrc())!"), "800\n");
}

// An owned-call result is the same fresh producer (section 28.3 row 1).
BEZEL_TEST(imported_nullcond_enumerable_arg_9856,
           owned_call_result_at_nullcond_iterable_formal_28_3) {
    expectClean(run("", "keep?.Take(Runner.Make())!"), "800\n");
}

// A NAMED source is a borrow: the wrapper must not own (and dispose) it, so it
// survives all 200 iterations and is reclaimed once, by its own scope.
BEZEL_TEST(imported_nullcond_enumerable_arg_9856,
           named_borrowed_source_at_nullcond_iterable_formal_28_3) {
    expectClean(run(
        "  public static method Many(keep: Box?): int\n"
        "    var src := new TSource();\n"
        "    var t := 0;\n"
        "    for var i in 0..<3 do\n"
        "      t := t + keep?.Take(src)!;\n"
        "    end for;\n"
        "    return t;\n"
        "  end Many;\n",
        "Many(keep) / 3"), "800\n");
}

// A NAMED `Array<int>` at the `?.` imported formal (the issue's "probably the
// same"): wrapped in the section 29.11 wrapper, borrowed, not disposed by it.
BEZEL_TEST(imported_nullcond_enumerable_arg_9856,
           named_array_at_nullcond_iterable_formal_29_11) {
    expectClean(run(
        "  public static method Arr(keep: Box?): int\n"
        "    using var arr := new Array<int>(4);\n"
        "    arr.Add(1); arr.Add(2); arr.Add(3); arr.Add(4);\n"
        "    var t := 0;\n"
        "    for var i in 0..<3 do\n"
        "      t := t + keep?.Take(arr)!;\n"
        "    end for;\n"
        "    return t;\n"
        "  end Arr;\n",
        "Arr(keep) / 3"), "800\n");
}

// Two fresh arguments in one `?.` call: each wrapper is disposed once.
BEZEL_TEST(imported_nullcond_enumerable_arg_9856,
           two_fresh_arguments_at_nullcond_imported_callee_28_3) {
    expectClean(run("", "keep?.Two(new TSource(), new LocalSrc())!"),
                "1600\n");
}

// The imported callee reads the parameter and then throws: the unwind edge
// disposes the wrapper once (section 28.2); the catch arm swallows.
BEZEL_TEST(imported_nullcond_enumerable_arg_9856,
           nullcond_imported_callee_throws_after_reading_28_3) {
    expectClean(run(
        "  public static method Try(keep: Box?): int\n"
        "    var r := 0;\n"
        "    try\n"
        "      r := keep?.Late(new TSource())!;\n"
        "    catch\n"
        "      InvalidOperationException => Note(),\n"
        "    end try;\n"
        "    return r;\n"
        "  end Try;\n",
        "Try(keep)"), "0\n");
}

// Boundary control (green on the base): a NULL receiver. Section 7.5 skips the
// argument, so `Fresh()` never runs (`evals` stays 0) and no wrapper exists to
// dispose. The wrapper's scope-end slot is read on this arm, so a fix that left
// it un-initialised (a bare alloca) reads garbage here and crashes under ASan.
BEZEL_TEST(imported_nullcond_enumerable_arg_9856,
           control_null_receiver_evaluates_no_argument_7_5) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLib});
    mods.push_back({"Conf", R"BZL(module Conf;
import Lib;
public class Program
  private static evals: int := 0;
  public static method Fresh(): owned TSource
    evals := evals + 1;
    return new TSource();
  end Fresh;
  public static method Main()
    var total := 0;
    var keep: Box? := null;
    for var i in 0..<200 do
      total := total + (keep?.Take(Fresh()) ?? 0);
    end for;
    Console.WriteLine(total.ToString() + " " + evals.ToString());
  end Main;
end Program;
)BZL"});
    expectClean(runAotModulesChecked(std::move(mods), "Conf"), "0 0\n");
}
