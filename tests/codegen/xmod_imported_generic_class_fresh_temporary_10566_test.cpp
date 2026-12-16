// #10566 — an IMPORTED generic class's method `Id(x: T): T` at `T = string`,
// called with a FRESH TEMPORARY argument (`b.Id("i" + s)`), reads past the end
// of a heap block.
//
// SPEC. §28.3 *Bare-type-parameter returns* clause 1 ("returning a parameter
// copies the value") and clause 3 ("at a value or runtime-managed
// instantiation the result is not a borrow"); §28.9: a `string` is
// runtime-managed and every holder releases exactly one reference; §14.1 /
// §2.8.3: an imported generic class instantiated at `string` behaves as the
// local one. So the callee mints the copy at every exit and the caller
// transfers that one reference — the fresh temporary argument and the result
// are each released exactly once.
//
// THE SHAPE. Two modules: the exporter declares `B<T>` with `Id(x: T): T`;
// the importer instantiates it at `T = string` and calls `Id` with the
// concatenation `"i" + s` — a FRESH TEMPORARY. The same call with a named
// local argument (`b.Id(s)`) is clean, and the same shape in ONE module is
// clean.
//
// MEASURED on the fix's parent tree (the row is RED there):
//   `ERROR: AddressSanitizer: heap-buffer-overflow ... READ of size 8 ...
//   located 24 bytes after 32-byte region` — rc 1.
//
// MEASURED on the tip (r30-c1): the program prints 890 and neither
// AddressSanitizer nor LeakSanitizer fires.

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

// The two-module oracle: compile `Lib3` and `App` into separate artifacts and
// link `App` against `Lib3`, exactly as `bezelc --import` does.
JitResult runTwoModule(const std::string& lib, const std::string& app) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib3", lib});
    mods.push_back({"App", app});
    return runAotModulesChecked(mods, "App");
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally, it printed EXACTLY the expected output, and neither
// AddressSanitizer nor LeakSanitizer fired. The heap-buffer-overflow the
// defect produced IS an AddressSanitizer report, so "no report" is the
// overflow half of the row.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(bezel::test::aot_detail::hasSanitizerReport(
        diagnosticText(r)));
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// The exporting module: a generic class whose member's parameter AND result
// are the class's own `T`.
const char* kLib3 = R"BZ(
module Lib3;
public class B<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method Id(x: T): T
    return x;
  end Id;
end B;
)BZ";

// The importing module: `B` instantiated at `string`, `Id` called with a FRESH
// TEMPORARY argument.
//
// The 200 iterations are the amplifier: the overflow is reported by ASan on
// the first iteration, and the loop keeps the program's own work in the same
// shape as the issue's repro.
const char* kApp = R"BZ(
module App;
import Lib3;
public class Prog
  public static method Main()
    var t := 0;
    for var i in 0..<200 do
      var s := "w" + i.ToString();
      using var b := new B<string>(s);
      var r := b.Id("i" + s);
      t := t + r.Length;
    end for;
    Console.WriteLine(t);
  end Main;
end Prog;
)BZ";

BEZEL_TEST(xmod_imported_generic_class_fresh_temporary_10566,
           issue_repro_imported_generic_class_bare_t_method_with_a_fresh_temporary_argument_spec_28_3_28_9_v0_361) {
    const JitResult r = runTwoModule(kLib3, kApp);
    ranAndPrinted(r, "890\n");
    assertNoLeak(r);
}
