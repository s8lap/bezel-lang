// fix #10611 (§15.4 *Collection literals* / §22.6 *Implicit conversions and
// tie-breaking* / §22.5 *Optional parameters and named arguments*, v0.361): an
// IMPORTED OVERLOADED constructor set called with a COLLECTION LITERAL picked
// the exact-arity candidate — the one whose parameter cannot admit the
// literal at all — and the call was then ABANDONED: no constructor call was
// emitted, the constructor body never ran, and the instance was degraded to a
// default-initialized one (the §17.13 residual-loudness #2658 warning fired
// and the program printed a WRONG value).
//
// THE DEFECT (MEASURED on r30-c1 @ 0ff064590, two modules: a real
// `bezelc -c lib.bzl` + `bezelc --import lib.o main.bzl`):
//
//   // lib.bzl
//   module Lib;
//   public class C
//     public Sum: int := 0;
//     public constructor(xs: Array<int>, k: int := 10)
//       Sum := xs.Count + k;
//     end constructor;
//     public constructor(name: string)
//       Sum := name.Length;
//     end constructor;
//   end C;
//
//   // main.bzl
//   Console.WriteLine((new Lib.C([5, 6])).Sum.ToString());
//
//   base:  "internal: no constructor call could be lowered for this imported
//           type, so the constructor body will not run and every field it
//           assigns keeps its default (degraded to a default-initialized
//           instance) — #2658"  and the program printed `0`;
//   fix:   the program prints `12` (`xs.Count + k` = 2 + 10).
//
// THE SPEC. §15.4: "A collection literal has no standalone type. It is
// well-typed only in a context that provides the target type" — and at a
// `new` site the candidate set IS that context: each candidate's formal type
// is a candidate target type for the literal. §22.6's applicability step
// ("Applicability over the (substituted) signatures") therefore rules OUT the
// candidate whose formal is not a §15.4 target, and the candidate whose
// formal IS one is the call's constructor. §22.5's defaulted parameter is
// what took the collection candidate out of the exact-arity tier (its arity is
// 2 — a defaulted parameter still counts — against the string candidate's 1),
// so the exact-arity candidate was adopted instead.
//
// THE SAME-MODULE TWIN WAS BROKEN TOO (MEASURED on the base: the twin
// printed `0`, and one spelling SEGFAULTED) — the §22.6 ranking could not
// judge the column at all, on either side of the module boundary. §2.8.3
// rule 4: "the program types the same way whichever artifact declared the
// type". These rows pin BOTH sides.
//
// ORACLE. `runAotModules` / `runAotModulesChecked` (the multi-module AOT
// oracles, #6379): the library is compiled to an object and the importer is
// compiled against it, exactly as `bezelc -c` + `bezelc --import` do. The
// leak row runs 200 iterations under generated-code AddressSanitizer with
// LeakSanitizer ON.

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;
using bezel::test::runAotModulesChecked;

namespace {

// The issue's library: an OVERLOADED constructor set whose collection-taking
// candidate carries a §22.5 DEFAULTED parameter (so its arity is 2 and the
// exact-arity tier picks the string candidate), and whose string candidate
// cannot admit a collection literal at all.
const char* kLib =
    "module Lib; "
    "public class C "
    "  public Sum: int := 0; "
    "  public constructor(xs: Array<int>, k: int := 10) "
    "    Sum := xs.Count + k; "
    "  end constructor; "
    "  public constructor(name: string) "
    "    Sum := name.Length; "
    "  end constructor; "
    "end C;";

// The same class with the two candidates DECLARED IN THE OPPOSITE ORDER —
// §22.6's ranking must not depend on the declaration order (the issue's
// reviewer probes g04 / g05).
const char* kLibReversed =
    "module Lib; "
    "public class C "
    "  public Sum: int := 0; "
    "  public constructor(name: string) "
    "    Sum := name.Length; "
    "  end constructor; "
    "  public constructor(xs: Array<int>, k: int := 10) "
    "    Sum := xs.Count + k; "
    "  end constructor; "
    "end C;";

// The same-module twin: the identical class, declared in the SAME module as
// the call site (§2.8.3 rule 4 — the program must type the same way). It is
// spelled inline by `runSameModule` below.

std::string appSource(const std::string& body) {
    return "module App; import System; import Lib; "
           "public class Program "
           "  public static method Main(): int " + body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

JitResult runImported(const std::string& body, bool reversed = false) {
    return runAotModules({ModuleSource{"Lib", reversed ? kLibReversed : kLib},
                           ModuleSource{"App", appSource(body)}},
                         "App");
}

// The same-module twin, in ONE module (no import at all).
JitResult runSameModule(const std::string& body) {
    std::string app =
        "module App; import System; "
        "public class C "
        "  public Sum: int := 0; "
        "  public constructor(xs: Array<int>, k: int := 10) "
        "    Sum := xs.Count + k; "
        "  end constructor; "
        "  public constructor(name: string) "
        "    Sum := name.Length; "
        "  end constructor; "
        "end C; "
        "public class Program "
        "  public static method Main(): int " + body +
        "    return 0; "
        "  end Main; "
        "end Program;";
    return runAotModules({ModuleSource{"App", app}}, "App");
}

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
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                    leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code, and it printed EXACTLY the expected output.
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// §15.4 / §22.6 (v0.361), #10611's own repro: the IMPORTED overloaded
// constructor set, called with a collection literal. The candidate whose
// parameter admits the literal is the call's constructor, so its body runs and
// the construction observes `xs.Count + k` = 12.
//
// RED on the base: the call was abandoned (the #2658 "no constructor call
// could be lowered for this imported type" warning) and the program printed
// `0`.
BEZEL_TEST(xmod_imported_overloaded_ctor_collection_literal_10611,
           imported_overloaded_constructor_set_binds_the_collection_candidate) {
    JitResult r = runImported(
        "Console.WriteLine((new Lib.C([5, 6])).Sum.ToString()); ");
    expectRan(r, 0, "12\n");
}

// The same, with the two candidates declared in the OPPOSITE order: §22.6's
// ranking must not depend on the declaration order.
BEZEL_TEST(xmod_imported_overloaded_ctor_collection_literal_10611,
           imported_overloaded_constructor_set_reversed_declaration_order) {
    JitResult r = runImported(
        "Console.WriteLine((new Lib.C([5, 6])).Sum.ToString()); ",
        /*reversed=*/true);
    expectRan(r, 0, "12\n");
}

// The SAME-MODULE twin (§2.8.3 rule 4): the identical class, declared in the
// calling module. It must observe the same value.
//
// RED on the base: the local twin printed `0` too — the §22.6 ranking could
// not judge the collection-literal column on EITHER side of the boundary.
BEZEL_TEST(xmod_imported_overloaded_ctor_collection_literal_10611,
           same_module_twin_observes_the_same_value) {
    JitResult r = runSameModule(
        "Console.WriteLine((new C([5, 6])).Sum.ToString()); ");
    expectRan(r, 0, "12\n");
}

// The leak row: 200 constructions of the imported object, each materializing a
// fresh collection for the borrowing formal (§28.3 *Unbound owned
// temporaries*). The caller owns the fresh collection and must release it
// exactly once — under LeakSanitizer, a missing release is a leak and a
// double release is an AddressSanitizer report.
//
// RED on the base: the call was abandoned, so the program printed `0` (and
// the #2658 warning fired).
BEZEL_TEST(xmod_imported_overloaded_ctor_collection_literal_10611,
           imported_overloaded_constructor_set_loop_200_leak_checked) {
    JitResult r = runAotModulesChecked(
        {ModuleSource{"Lib", kLib},
         ModuleSource{"App", appSource(
             "var s := 0; "
             "for var i in 0..<200 do s := s + (new Lib.C([5, 6])).Sum; end; "
             "Console.WriteLine(\"sum=\" + s.ToString()); ")}},
        "App");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    expectRan(r, 0, "sum=2400\n");
    assertNoLeak(r);
}
