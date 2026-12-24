// #11375 (§22.5 / §22.10 / §2.8.3 rule 4, v0.376): a `new P()` with an EMPTY
// argument list against an IMPORTED class whose primary constructor declares a
// parameter. §22.5: "Every parameter that declares no default must be bound,
// positionally or by name", and the rule reaches "a call, a `new` expression,
// and a record construction alike" — so the empty list must be refused with
// the same §22.5 diagnostic the one-module twin gives.
//
// MEASURED on staging `r30-c1` at d74ba724b: the call compiled clean, the
// parameter held zero (a null `string`), and the program died with a
// segmentation fault at the first read of it. The same class in ONE module was
// refused, and so was the imported `new P(1)` against a two-parameter
// `class P(k: int, j: int)` — the check existed; an empty argument list went
// round it.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::runAotModules;
using bezel::test::runAotModulesChecked;

namespace {

// The library module `OLib` and the program module `M` that constructs from it.
std::vector<bezel::test::ModuleSource> pair(const std::string& library,
                                             const std::string& statement) {
    return {{"OLib", library},
            {"M",
             "module M; import System; import OLib; "
             "public class Program "
             "  public static method Main(): int "
             "    " + statement +
                 "; "
                 "    return 0; "
                 "  end Main; "
             "end Program; "}};
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const bezel::test::JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// RED WITHOUT THE FIX: the string parameter of an imported primary
// constructor is left unbound, and the program reads a null `string`.
BEZEL_TEST(xmod_imported_primary_ctor,
           empty_args_required_string_param_refused_11375_spec_22_5) {
    const auto r = runAotModules(
        pair("module OLib; import System; "
             "public class Q(s: string) "
             "  public method S(): int => s.Length; "
             "end Q; ",
             "Console.WriteLine(new Q().S())"),
        "M");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`new Q`: required parameter `s` is not supplied"));
}

// RED WITHOUT THE FIX: the int parameter is left unbound and reads zero.
BEZEL_TEST(xmod_imported_primary_ctor,
           empty_args_required_int_param_refused_11375_spec_22_5) {
    const auto r = runAotModules(
        pair("module OLib; import System; "
             "public class P(k: int) "
             "  public method S(): int => k; "
             "end P; ",
             "Console.WriteLine(new P().S())"),
        "M");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`new P`: required parameter `k` is not supplied"));
}

// RED WITHOUT THE FIX: the class-typed parameter is left unbound and the
// program SEGFAULTS at the first member read of it.
BEZEL_TEST(xmod_imported_primary_ctor,
           empty_args_required_class_param_refused_11375_spec_22_5) {
    const auto r = runAotModules(
        pair("module OLib; import System; "
             "public class B public v: int := 7; end B; "
             "public class P(b: B) "
             "  public method S(): int => b.v; "
             "end P; ",
             "Console.WriteLine(new P().S())"),
        "M");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`new P`: required parameter `b` is not supplied"));
}

// RED WITHOUT THE FIX: the same shape at a GENERIC imported class, whose
// primary parameter is the class's own type parameter.
BEZEL_TEST(xmod_imported_primary_ctor,
           empty_args_required_param_generic_refused_11375_spec_22_5) {
    const auto r = runAotModules(
        pair("module OLib; import System; "
             "public class G<T>(k: T) "
             "  public method S(): string => $\"{k}\"; "
             "end G; ",
             "Console.WriteLine(new G<int>().S())"),
        "M");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`new G`: required parameter `k` is not supplied"));
}

// A BOUNDARY CONTROL: the class declares a PARAMETERLESS body constructor
// beside its primary one (§22.10's convenience constructor), so the empty
// list selects the body constructor and the primary's parameter is never
// bound. RED under a fix that runs the primary check even when a body
// constructor exists.
BEZEL_TEST(xmod_imported_primary_ctor,
           body_constructor_beside_primary_admitted_11375_spec_22_10) {
    const auto r = runAotModules(
        pair("module OLib; import System; "
             "public class P(k: int) "
             "  public method S(): int => k; "
             "  public constructor() this(42); end constructor; "
             "end P; ",
             "Console.WriteLine(new P().S())"),
        "M");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("42\n"));
}

// A BOUNDARY CONTROL: the empty argument list at an imported class whose
// primary parameters all declare a default the metadata carries, crossed
// 200 times under the checked oracle (ASan + LeakSanitizer) — the string
// each construction holds is read, and nothing leaks. RED under a fix that
// refuses the empty list at an imported class whose parameters are all
// defaulted, and under a fix that leaves the default unbound.
BEZEL_TEST(xmod_imported_primary_ctor,
           all_defaulted_primary_params_200x_no_leak_11375_spec_22_5) {
    const auto r = runAotModulesChecked(
        {{"OLib",
          "module OLib; import System; "
          "public class P(k: string := \"x\") "
          "  public method S(): int => k.Length; "
          "end P; "},
         {"M",
          "module M; import System; import OLib; "
          "public class Program "
          "  public static method Main(): int "
          "    var n := 0; "
          "    var i := 0; "
          "    while i < 200 do "
          "      using var p := new P(); "
          "      n := n + p.S(); "
          "      i := i + 1; "
          "    end while; "
          "    Console.WriteLine(n); "
          "    return 0; "
          "  end Main; "
          "end Program; "}},
        "M");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
    assertNoLeak(r);
}
