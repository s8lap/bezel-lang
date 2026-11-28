// Cross-module codegen -- the IMPORTED twin of issue 9860: spec section 29.11
// (a user `IEnumerable<T>` class at a pure `IEnumerable<T>` formal reaches the
// callee as the vtable-backed enumerable), section 27.7 (a call through a
// function value binds its arguments to the function type's formals) and
// section 28.3 *Unbound owned temporaries*, v0.360.
//
// A function value bound to an IMPORTED method (a method group of a class in
// another module) was called with the raw class instance at its
// `IEnumerable<int>` formal: the function-value invoke path never applied the
// section 29.11 wrap the direct-call paths apply, so the imported method read
// the instance through a vtable it does not have.
//
// Every row goes through runAotModulesChecked (generated-code ASan + LSan) and
// loops 200 times. `TSource` yields 1, 2, 3, 4, so `Count()` is 4.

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
end TSource;
public class Runner
  public static method RB(v: IEnumerable<int>): int return v.Count(); end RB;
  public static method Read(owned v: IEnumerable<int>): int
    return v.Count();
  end Read;
end Runner;
)BZL";

// `members` are extra Program members and must define `Go(i: int): int`.
std::string app(const std::string& members) {
    return R"BZL(module Conf;
import Lib;
public class Program
)BZL" + members + R"BZL(
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      total := total + Go(i);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
}

JitResult run(const std::string& members) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLib});
    mods.push_back({"Conf", app(members)});
    return runAotModulesChecked(std::move(mods), "Conf");
}

}  // namespace

// A method group of an IMPORTED static method at a borrowed formal.
BEZEL_TEST(imported_fn_value_enumerable_arg_9860,
           imported_method_group_borrowed_formal_29_11_27_7) {
    expectClean(run(
        "  public static method Go(i: int): int\n"
        "    var f: (IEnumerable<int>) -> int := Runner.RB;\n"
        "    return f(new TSource());\n"
        "  end Go;\n"), "800\n");
}

// The same at an `owned` formal: the imported method owns and disposes the
// wrapper (section 28.3).
BEZEL_TEST(imported_fn_value_enumerable_arg_9860,
           imported_method_group_owned_formal_28_3_transferred_temporary) {
    expectClean(run(
        "  public static method Go(i: int): int\n"
        "    var f: (owned IEnumerable<int>) -> int := Runner.Read;\n"
        "    var q := new TSource();\n"
        "    return f(move q);\n"
        "  end Go;\n"), "800\n");
}
