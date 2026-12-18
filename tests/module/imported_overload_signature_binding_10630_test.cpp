// Regression test for issue #10630 — an IMPORTED class's exported OVERLOAD
// bound to the WRONG LLVM symbol: the call reached a DIFFERENT method's body
// (a non-exported sibling declared earlier with the same name) and silently
// observed that sibling's value.
//
// THE DEFECT, MEASURED on the pre-fix tree (r30-c1 @ 32d2a9e58, `bezelc`
// built from it), two modules and a real `bezelc -c` + `bezelc --import`:
//
//   // lib.bzl
//   module OverloadLib;
//   public class Q
//     public static method Priv(x: int): int    return x * 2;    end Priv;
//     private static method Priv(): int          return 111;     end Priv;
//     public static method Priv(y: string): int  return y.Length; end Priv;
//   end Q;
//
//   // app.bzl
//   module OverloadApp; import System; import OverloadLib;
//   public class Program
//     public static method Main(): int
//       Console.WriteLine("pint=" + OverloadLib.Q.Priv(21).ToString());
//       Console.WriteLine("pstr=" + OverloadLib.Q.Priv("abc").ToString());
//       return 0;
//     end Main;
//   end Program;
//
//   imported      : pint=42   pstr=111     <- 111 is the PRIVATE body
//   same-module   : pint=42   pstr=3       <- the twin, the correct answer
//
// WHY. The exporter named every method `bz$<Class>$<method>` and let LLVM's
// own uniquifier separate the same-named ones with a suffix (`.2`, `.3`, ...)
// assigned in DEFINITION ORDER; the importer — which sees only the EXPORTED
// surface, the private sibling is not in the metadata — asked LLVM for the
// same base names and got ITS OWN suffix sequence. The two sequences
// disagree, so the consumer's call to the `string` overload was emitted
// against the symbol the exporter had given the PRIVATE overload. The suffix
// was not even stable inside ONE module: it is a module-wide uniquifier
// counter, so a second class with its own overload pair shifted it
// (`bz$S2.A$Foo`, `bz$S2.A$Foo.2`, `bz$S2.B$Foo`, `bz$S2.B$Foo.3`).
//
// THE FIX keys the linkage symbol by the member's FULL SIGNATURE (§22.6's
// overload identity: arity + parameter types), which the exporter and the
// importer compute identically — never by name, never by declaration order.
// The measured symbol names are now
//   bz$OverloadLib.Q$Priv          (the private, parameterless overload)
//   bz$OverloadLib.Q$Priv$int      (the int overload)
//   bz$OverloadLib.Q$Priv$string   (the string overload)
//
// THE DOCUMENTS REQUIRE.
//   * spec §22.6 (v0.361): an overload set is decided by arity and parameter
//     types, so `Priv(21)` and `Priv("abc")` are DISTINCT candidates and
//     each must reach ITS OWN body.
//   * spec §2.8.3 rule 4 (v0.361): the program runs the same whichever
//     artifact declared it — the cross-module answer and the same-module
//     answer must be the same VALUE.
//   * spec §2.8.2 (v0.361): the artifact interface carries the exported
//     surface; a symbol-level aliasing that routes the consumer's call to a
//     DIFFERENT overload's body is not a visibility question.
//
// THE ORACLE. `runAotModules` — a real `-c` library object and an `--import`
// app, compiled, linked and run; the rows assert the EXACT stdout and the
// exit code. The leak row uses `runAotModulesChecked` (ASan/LSan) over 201
// iterations, so a wrong binding that also leaked could not hide.
//
// EVERY ROW IS RED WITHOUT THE FIX. Each shape carries a NON-EXPORTED
// same-named sibling — the issue's own trigger — so the pre-fix compiler
// binds the exported overloads to the sibling's body (and, for the
// user-type-parameter row, to a body of the WRONG ARITY, which CRASHES the
// program). The pre-fix values are named row by row below.
//
// EVERY ROW IS RUN BOTH WAYS: the cross-module pair and the SAME-MODULE
// twin (the same declarations in one compilation unit) must print the same
// thing — that is §2.8.3 rule 4 stated as an oracle.
//
// TWO SHAPES ARE NOT ROWS HERE, and the reason is in the lane contract §7
// ("a gtest row that is green on the base pins nothing"): a VIRTUAL overload
// and a GENERIC CLASS's overload are green on the base, so they are corpus
// candidates, not rows.
//
//   * a VIRTUAL overload is dispatched through the VTABLE, not through a
//     linkage symbol, so the pre-fix suffix mis-binding cannot reach it (the
//     pre-fix compiler answers `v1=42`, `v2=3` — the right values). Its
//     probe, and a SEPARATE defect the probes found — a non-exported VIRTUAL
//     member SHIFTS the vtable slots, because the exporter's slot order
//     includes it and the importer's does not — are in the lane's probe
//     directory and in the handback.
//   * a GENERIC CLASS's private sibling is CARRIED in the metadata (so the
//     importer can re-parse a constructor body that calls it), so the
//     importer sees it and the pre-fix suffixes happen to agree.
//
// The lane's probe directory holds both probes and the full matrix:
// `/var/tmp/bezel-scratch/r47-m58-10630/probes/`.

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

// The library module: the class under test. `body` is the class declaration.
std::string lib(const std::string& body) {
    return "module OverloadLib;\n" + body;
}

// The importing application: `calls` is the sequence of Console.WriteLine
// statements of its Main.
std::string app(const std::string& calls) {
    return "module OverloadApp;\n"
           "import System;\n"
           "import OverloadLib;\n"
           "public class Program\n"
           "  public static method Main(): int\n" + calls +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The SAME-MODULE twin: the same declarations in ONE compilation unit, with
// the calls unqualified. §2.8.3 rule 4: the two must agree.
std::string twin(const std::string& body, const std::string& calls) {
    return "module OverloadLib;\n"
           "import System;\n" + body +
           "public class Program\n"
           "  public static method Main(): int\n" + calls +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// Run the shape BOTH ways and assert the two agree and equal `expected`.
void bothWays(const std::string& body, const std::string& crossCalls,
              const std::string& twinCalls, const std::string& expected) {
    std::vector<ModuleSource> mods;
    mods.push_back({"OverloadLib", lib(body)});
    mods.push_back({"OverloadApp", app(crossCalls)});
    JitResult cross = bezel::test::runAotModules(mods, "OverloadApp");
    ranWith(cross, expected);

    std::vector<ModuleSource> one;
    one.push_back({"OverloadLib", twin(body, twinCalls)});
    JitResult same = bezel::test::runAotModules(one, "OverloadLib");
    ranWith(same, expected);
}

// The class of the ISSUE'S REPRO — a non-exported sibling declared BETWEEN
// two exported overloads.
const char kStaticOverloads[] =
    "public class Q\n"
    "  public static method Priv(x: int): int\n"
    "    return x * 2;\n"
    "  end Priv;\n"
    "  private static method Priv(): int\n"
    "    return 111;\n"
    "  end Priv;\n"
    "  public static method Priv(y: string): int\n"
    "    return y.Length;\n"
    "  end Priv;\n"
    "end Q;\n";

}  // namespace

// ROW 1 — THE ISSUE'S REPRO.
//
// RED without the fix: the `string` overload's call reached the PRIVATE
// overload's body and printed `pstr=111` (the same-module twin prints
// `pstr=3`).
BEZEL_TEST(imported_overload_signature_binding_10630,
           imported_static_overload_reaches_its_own_body_spec_22_6) {
    bothWays(kStaticOverloads,
             "    Console.WriteLine(\"pint=\" + OverloadLib.Q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"pstr=\" + OverloadLib.Q.Priv(\"abc\").ToString());\n",
             "    Console.WriteLine(\"pint=\" + Q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"pstr=\" + Q.Priv(\"abc\").ToString());\n",
             "pint=42\npstr=3\n");
}

// ROW 2 — the private sibling declared FIRST: the other order.
//
// RED without the fix: the PRIVATE overload took the unsuffixed name, so the
// `int` overload's call reached the private body (`pint=111`).
BEZEL_TEST(imported_overload_signature_binding_10630,
           imported_overload_survives_a_private_sibling_declared_first_spec_22_6) {
    const char body[] =
        "public class Q\n"
        "  private static method Priv(): int\n"
        "    return 111;\n"
        "  end Priv;\n"
        "  public static method Priv(x: int): int\n"
        "    return x * 2;\n"
        "  end Priv;\n"
        "  public static method Priv(y: string): int\n"
        "    return y.Length;\n"
        "  end Priv;\n"
        "end Q;\n";
    bothWays(body,
             "    Console.WriteLine(\"pint=\" + OverloadLib.Q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"pstr=\" + OverloadLib.Q.Priv(\"abc\").ToString());\n",
             "    Console.WriteLine(\"pint=\" + Q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"pstr=\" + Q.Priv(\"abc\").ToString());\n",
             "pint=42\npstr=3\n");
}

// ROW 3 — INSTANCE overloads: the receiver is the `this` pointer, so the
// symbol carries the same key shape.
//
// RED without the fix: `pint=111`, `pstr=111`.
BEZEL_TEST(imported_overload_signature_binding_10630,
           imported_instance_overload_reaches_its_own_body_spec_22_6) {
    const char body[] =
        "public class Q\n"
        "  private method Priv(): int\n"
        "    return 111;\n"
        "  end Priv;\n"
        "  public method Priv(x: int): int\n"
        "    return x * 2;\n"
        "  end Priv;\n"
        "  public method Priv(y: string): int\n"
        "    return y.Length;\n"
        "  end Priv;\n"
        "end Q;\n";
    bothWays(body,
             "    var q := new OverloadLib.Q();\n"
             "    Console.WriteLine(\"pint=\" + q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"pstr=\" + q.Priv(\"abc\").ToString());\n",
             "    var q := new Q();\n"
             "    Console.WriteLine(\"pint=\" + q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"pstr=\" + q.Priv(\"abc\").ToString());\n",
             "pint=42\npstr=3\n");
}

// ROW 4 — overloads differing by ARITY (§22.6's first discriminator). The
// private sibling has a THIRD arity (a 0-arg private one would duplicate the
// exported 0-arg overload's signature).
//
// RED without the fix: the exported 0-arg overload reached the private
// 3-arg body and the other two shifted onto it — `a0=999`, `a1=7`, `a2=2`.
BEZEL_TEST(imported_overload_signature_binding_10630,
           imported_overload_by_arity_reaches_its_own_body_spec_22_6) {
    const char body[] =
        "public class Q\n"
        "  private static method Priv(x: int, y: int, z: int): int\n"
        "    return 999;\n"
        "  end Priv;\n"
        "  public static method Priv(): int\n"
        "    return 7;\n"
        "  end Priv;\n"
        "  public static method Priv(x: int): int\n"
        "    return x * 2;\n"
        "  end Priv;\n"
        "  public static method Priv(x: int, y: int): int\n"
        "    return x + y;\n"
        "  end Priv;\n"
        "end Q;\n";
    bothWays(body,
             "    Console.WriteLine(\"a0=\" + OverloadLib.Q.Priv().ToString());\n"
             "    Console.WriteLine(\"a1=\" + OverloadLib.Q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"a2=\" + OverloadLib.Q.Priv(1,2).ToString());\n",
             "    Console.WriteLine(\"a0=\" + Q.Priv().ToString());\n"
             "    Console.WriteLine(\"a1=\" + Q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"a2=\" + Q.Priv(1,2).ToString());\n",
             "a0=7\na1=42\na2=3\n");
}

// ROW 5 — overloads differing by PARAMETER TYPE (§22.6's second
// discriminator): int / bool / string.
//
// RED without the fix: `t1=999`, `t2=1`, `t3=2`.
BEZEL_TEST(imported_overload_signature_binding_10630,
           imported_overload_by_parameter_type_reaches_its_own_body_spec_22_6) {
    const char body[] =
        "public class Q\n"
        "  private static method Priv(): int\n"
        "    return 999;\n"
        "  end Priv;\n"
        "  public static method Priv(x: int): int\n"
        "    return 1;\n"
        "  end Priv;\n"
        "  public static method Priv(x: bool): int\n"
        "    return 2;\n"
        "  end Priv;\n"
        "  public static method Priv(x: string): int\n"
        "    return 3;\n"
        "  end Priv;\n"
        "end Q;\n";
    bothWays(body,
             "    Console.WriteLine(\"t1=\" + OverloadLib.Q.Priv(1).ToString());\n"
             "    Console.WriteLine(\"t2=\" + OverloadLib.Q.Priv(true).ToString());\n"
             "    Console.WriteLine(\"t3=\" + OverloadLib.Q.Priv(\"s\").ToString());\n",
             "    Console.WriteLine(\"t1=\" + Q.Priv(1).ToString());\n"
             "    Console.WriteLine(\"t2=\" + Q.Priv(true).ToString());\n"
             "    Console.WriteLine(\"t3=\" + Q.Priv(\"s\").ToString());\n",
             "t1=1\nt2=2\nt3=3\n");
}

// ROW 6 — CONSTRUCTORS: the constructor is an overloadable member too, and
// its linkage symbol is `bz$<Class>$ctor`.
//
// RED without the fix: the exported 0-arg constructor reached the private
// constructor's body (`k0=999`) and the other two shifted onto it — `k1=7`,
// `k2=42`.
BEZEL_TEST(imported_overload_signature_binding_10630,
           imported_constructor_overload_reaches_its_own_body_spec_22_6) {
    const char body[] =
        "public class Q\n"
        "  public Sum: int := 0;\n"
        "  private constructor(z: bool)\n"
        "    Sum := 999;\n"
        "  end constructor;\n"
        "  public constructor()\n"
        "    Sum := 7;\n"
        "  end constructor;\n"
        "  public constructor(x: int)\n"
        "    Sum := x * 2;\n"
        "  end constructor;\n"
        "  public constructor(x: int, y: string)\n"
        "    Sum := x * 2 + y.Length;\n"
        "  end constructor;\n"
        "end Q;\n";
    bothWays(body,
             "    Console.WriteLine(\"k0=\" + (new OverloadLib.Q()).Sum.ToString());\n"
             "    Console.WriteLine(\"k1=\" + (new OverloadLib.Q(21)).Sum.ToString());\n"
             "    Console.WriteLine(\"k2=\" + (new OverloadLib.Q(21, \"abc\")).Sum.ToString());\n",
             "    Console.WriteLine(\"k0=\" + (new Q()).Sum.ToString());\n"
             "    Console.WriteLine(\"k1=\" + (new Q(21)).Sum.ToString());\n"
             "    Console.WriteLine(\"k2=\" + (new Q(21, \"abc\")).Sum.ToString());\n",
             "k0=7\nk1=42\nk2=45\n");
}

// ROW 7 — a USER TYPE parameter (§11.6's named type): the key names the
// type, not just a primitive.
//
// RED without the fix: the exported `int` overload reached the private
// 0-arg body and the `Box` overload reached a body of the WRONG ARITY — the
// program CRASHED (MEASURED: exit 139, a SIGSEGV).
BEZEL_TEST(imported_overload_signature_binding_10630,
           imported_overload_with_a_user_type_parameter_spec_22_6) {
    const char body[] =
        "public class Box\n"
        "  public N: int := 5;\n"
        "end Box;\n"
        "public class Q\n"
        "  private static method Priv(): int\n"
        "    return 999;\n"
        "  end Priv;\n"
        "  public static method Priv(b: Box): int\n"
        "    return b.N;\n"
        "  end Priv;\n"
        "  public static method Priv(n: int): int\n"
        "    return n * 2;\n"
        "  end Priv;\n"
        "end Q;\n";
    bothWays(body,
             "    Console.WriteLine(\"u1=\" + OverloadLib.Q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"u2=\" + OverloadLib.Q.Priv(new OverloadLib.Box()).ToString());\n",
             "    Console.WriteLine(\"u1=\" + Q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"u2=\" + Q.Priv(new Box()).ToString());\n",
             "u1=42\nu2=5\n");
}

// ROW 8 — THE LEAK ROW: the issue's repro, 201 iterations, under ASan/LSan.
// Each iteration allocates a fresh string and hands it to the `string`
// overload, so a binding that reached the wrong body (and a signature that
// mismatched the callee's) could not hide under the sanitizer's noise.
//
// The printed total is 694: the lengths of "s0".."s200" — 10 x 2 + 90 x 3 +
// 101 x 4 = 20 + 270 + 404.
//
// RED without the fix: the `string` overload's call reached the PRIVATE
// overload's body (a zero-argument method reading a garbage register), so
// the total was wrong; the row also pins that nothing leaked.
BEZEL_TEST(imported_overload_signature_binding_10630,
           imported_overload_loop_201_has_no_leak_spec_28_9) {
    std::vector<ModuleSource> mods;
    mods.push_back({"OverloadLib", lib(kStaticOverloads)});
    mods.push_back({"OverloadApp",
                    "module OverloadApp;\n"
                    "import System;\n"
                    "import OverloadLib;\n"
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    var total := 0;\n"
                    "    for var i in 0..200 do\n"
                    "      var s := $\"s{i}\";\n"
                    "      total := total + OverloadLib.Q.Priv(s);\n"
                    "    end for;\n"
                    "    Console.WriteLine(\"total=\" + total.ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n"});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods),
                                                     "OverloadApp");
    ranWith(r, "total=694\n");
    assertNoLeak(r);
}
