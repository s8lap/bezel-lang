// fix #9589 (§25 *Operator overloading*, §28.3 *Producers*, §28.9 *Runtime-
// managed types*, §2.5 / §2.6 *Module metadata*, v0.360): an IMPORTED callee's
// by-value record parameter is always read as ESCAPING, so the caller keeps
// the argument's payload alive for ever — a leak, even when the callee's body
// only reads it.
//
// THE DEFECT. A call to a user method hands the callee its arguments BY VALUE,
// and a by-value pass retains nothing (§9.7 / §35.4): the callee's copy SHARES
// the caller's +1. So the caller may release a record local at scope end only
// when the callee provably does not let the parameter outlive the call.
// §25 declares an operator overload a `public static` method, so an operator's
// operands are call arguments in exactly the same sense (§28.3).
//
// For a LOCAL callee the compiler reads the callee's body
// (`Emitter::isCalleeValueParamNonEscaping`). For an IMPORTED callee the body
// is invisible and module metadata carried no per-parameter non-escape bit, so
// every imported by-value parameter answered "escapes" and the caller's local
// leaked at every use — the imported read-only OPERATOR and the imported
// read-only plain METHOD alike (the review of the #9368 fix-forward measured
// 7600 B / 400 allocations over 200 iterations for each).
//
// THE FIX. The library COMPUTES the verdict while it compiles — with the very
// analysis the local path uses — and ships it as the method's
// `valueParamNonEscapeMask` (an additive trailing scalar of the member record,
// §2.5 / §2.6: no schema bump, a pre-fix library reads 0 = "every parameter
// escapes"); the importer reads it back for an imported callee.
//
// ORACLE. `runAotModulesChecked` (a real `-c` library object + an `--import`
// app, built under ASan/LSan with checked contracts); every row asserts the
// program's own stdout, the leak count over the issue's 200 iterations, and
// that neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
//
// FAIL-WITHOUT. Rows 1-3 are RED on the base (r30-c1 @ 4d4b67568): the app
// leaks 7600 B / 400 allocations (rows 1, 2, 3)
// over the 200 iterations. Row 4 is the suite's BOUNDARY CONTROL — imported
// callees that DO keep their parameter (an operator and a method
// returning an operand) must still be read as escaping: it is green
// on the base (the conservative verdict) and RED under a plausible wrong fix
// that releases the argument of every imported callee (a heap-use-after-free
// when the returned value is read after the local's scope ends).

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes (LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0).
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// The importing app: 200 iterations, each building a record local that owns a
// fresh string (so a missed release is a real heap allocation) and applying
// `useExpr` to it inside an inner scope. `useExpr` sees `s` (and `t`).
std::string app(const std::string& lib, const std::string& prelude,
                const std::string& useExpr) {
    return "module App; import System; import " + lib + ";\n" + prelude +
           "public class Program\n"
           "  public static method Main()\n"
           "    var i := 0;\n"
           "    var total := 0;\n"
           "    while i < 200 do\n"
           "      do\n"
           "        var s := new Tag(\"p\" + (i + 1000).ToString());\n"
           "        total := total + (" + useExpr + ");\n"
           "      end;\n"
           "      i := i + 1;\n"
           "    end;\n"
           "    Console.WriteLine(total);\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ROW 1 — THE ISSUE'S REPRO: an imported READ-ONLY operator. `s + 3` is a call
// of the library's `public static` operator method (§25); its body only reads
// `a.n.Length`, so the library's recorded verdict says the operand does not
// outlive the call and the caller releases `s` at its scope end (§28.9).
// 200 x ("pNNNN".Length 5 + 3) = 1600.
BEZEL_TEST(imported_value_param_nonescape_9589,
           imported_read_only_operator_operand_is_released_spec_25_28_9) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib;\n"
                    "public record Tag(n: string)\n"
                    "  public static method operator +(a: Tag, n: int): int =>"
                    " a.n.Length + n;\n"
                    "end Tag;\n"});
    mods.push_back({"App", app("Lib", "", "s + 3")});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranWith(r, "1600\n");
    assertNoLeak(r);
}

// ROW 2 — the plain-METHOD twin of row 1 (the imported twin the review of the
// #9368 fix-forward measured leaking the same bytes on the base). The same
// body as a `public static` method called by name (§28.3).
BEZEL_TEST(imported_value_param_nonescape_9589,
           imported_read_only_method_param_is_released_spec_28_3_28_9) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib2",
                    "module Lib2;\n"
                    "public record Tag(n: string)\n"
                    "  public static method Len(a: Tag, n: int): int =>"
                    " a.n.Length + n;\n"
                    "end Tag;\n"});
    mods.push_back({"App", app("Lib2", "", "Tag.Len(s, 3)")});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranWith(r, "1600\n");
    assertNoLeak(r);
}

// ROW 3 — the mask is indexed by PARAMETER POSITION and read for an INSTANCE
// method: the record is the SECOND formal (an off-by-one reading bit 0 would
// see the `int` and answer "escapes"), and the callee is a member of a class.
// 200 x ("pNNNN".Length 5 + 2) = 1400.
BEZEL_TEST(imported_value_param_nonescape_9589,
           imported_second_param_of_instance_method_is_released_spec_28_3) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib3",
                    "module Lib3;\n"
                    "public record Tag(n: string)\n"
                    "end Tag;\n"
                    "public class Counter\n"
                    "  public method Count(k: int, a: Tag): int =>"
                    " a.n.Length + k;\n"
                    "end Counter;\n"});
    mods.push_back({"App", app("Lib3", "", "(new Counter()).Count(2, s)")});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranWith(r, "1400\n");
    assertNoLeak(r);
}

// ROW 4 — BOUNDARY CONTROL: an imported callee that KEEPS its parameter must
// still be read as escaping. Two shapes in one program, each storing the kept
// value into a field of a longer-lived object of the APP and reading it AFTER
// the local's scope has ended, so a release of the argument would be a
// heap-use-after-free at `ReadF`:
//
//   * an operator that RETURNS its first operand (`s - t`). Its SECOND operand
//     `t` is only read, so the library's verdict is mixed — bit 0 clear, bit 1
//     set — and the row also pins that the mask is per parameter;
//   * a method that RETURNS its first parameter (`Tag.Pick(v, w)`).
//
// Green on the base (the conservative verdict). RED under a wrong fix that
// reads every imported by-value parameter as non-escaping (MEASURED: a
// heap-use-after-free in `bz$App.Holder$ReadF`). The escaping shapes leak
// their kept operand on the local path too (the conservative direction,
// unchanged by this fix), so the leak check is off for THIS row only
// (`detect_leaks=0`); the use-after-free and over-release checks stay on.
// 200 x 5 (the operator's kept operand) + 200 x 5 (the method's) = 2000.
BEZEL_TEST(imported_value_param_nonescape_9589,
           imported_callee_that_keeps_its_param_still_escapes_spec_28_9) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib4",
                    "module Lib4;\n"
                    "public record Tag(n: string)\n"
                    "  public static method operator -(a: Tag, b: Tag): Tag =>"
                    " a;\n"
                    "  public static method Pick(a: Tag, b: Tag): Tag => a;\n"
                    "end Tag;\n"});
    mods.push_back({"App",
                    "module App; import System; import Lib4;\n"
                    "public class Holder\n"
                    "  public _f: Tag := new Tag(\"\");\n"
                    "  public method ReadF(): int => _f.n.Length;\n"
                    "end Holder;\n"
                    "public class Program\n"
                    "  public static method Main()\n"
                    "    var i := 0;\n"
                    "    var total := 0;\n"
                    "    while i < 200 do\n"
                    "      using var h := new Holder();\n"
                    "      using var k := new Holder();\n"
                    "      do\n"
                    "        var s := new Tag(\"p\" + (i + 1000).ToString());\n"
                    "        var t := new Tag(\"q\" + (i + 2000).ToString());\n"
                    "        h._f := s - t;\n"
                    "        var v := new Tag(\"v\" + (i + 4000).ToString());\n"
                    "        var w := new Tag(\"w\" + (i + 5000).ToString());\n"
                    "        k._f := Tag.Pick(v, w);\n"
                    "      end;\n"
                    "      total := total + h.ReadF() + k.ReadF();\n"
                    "      i := i + 1;\n"
                    "    end;\n"
                    "    Console.WriteLine(total);\n"
                    "  end Main;\n"
                    "end Program;\n"});
    bezel::codegen::CodegenOptions opts;
    opts.checkedContracts = true;
    opts.sanitizeAddress = true;
    JitResult r = bezel::test::runAotModulesImpl(
        mods, "App", "imported_value_param_nonescape_9589::control", opts,
        "detect_leaks=0:exitcode=99:abort_on_error=0");
    ranWith(r, "2000\n");
}
