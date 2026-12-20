// Module — #10851 / §2.8.2 clause 2, §2.8.3 rule 4, §5.1 / §22.6
// (v0.363): the IMPORTED OVERLOAD arm's refusal names the FORMAL PARAMETER
// and is the §5.1 refusal, exactly as the one-module `new` refusal is.
//
// THE RULES.
//   §2.8.2 (v0.363) clause 2: "An external instantiation behaves identically
//     to a same-module instantiation of the same generic at the same
//     arguments."
//   §2.8.3 (v0.363) rule 4: the program types the same way whichever
//     artifact declared the type.
//   §5.1 (v0.363): the implicit-conversion rule the per-argument check runs.
//   §22.6 (v0.363): the overload-resolution rule the imported arm ranks the
//     candidates by.
//   The HOUSE's own twin rule — the one the imported channel's own header
//     states for itself ("the same rule, the same five diagnostic strings,
//     and the same `ce.span.begin` location the local path reports at, so a
//     cross-module rejection stays indistinguishable from the local one — the
//     property #3141 pins and #3173 exists to keep"), and the one #10823
//     enforced for the imported METHOD-call channel and #10843 for the
//     imported SINGLE-constructor channel.
//
// THE SHAPE (the issue's literal repro). The library declares an OVERLOADED
// class — two constructors — and the importer calls it with an argument that
// only ONE of the two candidates binds:
//
//     public class Two
//       public constructor(n: int) ...
//       public constructor(a: int, b: int) ...
//
// `new Two("a")` binds the FIRST candidate by §22.5 (the second leaves `b`
// unbound), so exactly ONE candidate survives §22.5 — and then the §5.1
// per-argument check judges the argument against that candidate's formal.
//
// THE DEFECT (MEASURED on the base `r30-c1` @ 58033a22e, REAL modules:
// `bezelc -c -o lib.o lib.bzl` then `bezelc -c app.bzl --import lib.o`).
// The two channels reported the SAME refusal in TWO SPELLINGS:
//
//   imported: "no overload of `new Two` is applicable to these arguments;
//             every candidate would require a conversion that §5.1 does
//             not admit as implicit (§22.6)"
//   one-module: "the argument `n` to `new Two` has a type that is not
//                implicitly convertible to the target type (§5.1)"
//
// The imported spelling is the §22.6 OVERLOAD-RESOLUTION message, and it
// names NO FORMAL AT ALL. The one-module spelling is the §5.1 refusal, and
// it names the formal that is wrong.
//
// THE ROOT CAUSE. The one-module overload arm
// (`ExprTC::checkNewExprArgs`'s `ctors.size() > 1` arm) has a
// `decls.size() == 1` case: when exactly ONE candidate survives the §22.5
// binder, that candidate IS the call's constructor and the call is judged by
// the §5.1 PER-ARGUMENT check alone (`checkArgsAgainstParams`). The
// IMPORTED overload arm (`ExprTC::checkImportedNewExprArgs`'s
// `ctors.size() != 1` arm) had no such case: it went straight to
// `resolveOverload`, whose §22.6 stage-4 diagnostic refuses when no
// candidate is applicable — so the imported channel never reached a §5.1
// site for this shape and never named a formal.
//
// THE ROWS. All three are RED on the base (the `src/` file reverted to the
// base, the test binary rebuilt, `--no-results-cache`): each asserts the
// §5.1 refusal naming the FORMAL, and the base reports the §22.6
// overload-resolution message instead.
//
//   * row 1 — the issue's literal repro (an IMPORTED class with TWO
//     constructors, one of which binds);
//   * row 2 — the TWO-FORMAL twin: the offending formal is the SECOND one
//     and its NAME (`m`) is not its ORDINAL (`2`), so "names the formal" and
//     "names the position" are different claims;
//   * row 3 — the same call with the arguments PASSED BY NAME and in the
//     REVERSE order, so the ARGUMENT's position (`m` is the FIRST argument)
//     and the FORMAL's ordinal (2) are different things again.
//
// The ONE-MODULE twins of the three rows are NOT gtest rows (lane contract
// §7: a row that is green on the base pins nothing — the one-module channel's
// wording is unchanged by this fix). They travel as conformance-corpus
// candidates in /var/tmp/bezel-scratch/r48-m16-10851/probes/
// corpus-candidates/.
//
// A NOTE ON THE LEAK ORACLE. These rows are COMPILE-TIME rejections: the
// program never runs, so there is nothing to leak and no runtime assertion
// to make. The oracle is the DIAGNOSTIC TEXT (the house's own words, at the
// house's own location) — pinned through `diagnosticMessageContains` and
// `failedAtCompileTimeWithRealLocation`.

#include <string>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAotModules — AOT harness
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The imported library.
//   `Two` — TWO constructors, `n: int` and `a: int, b: int` (row 1's shape):
//     `new Two("a")` binds the FIRST candidate by §22.5 and leaves the
//     second one unbound, so exactly ONE candidate survives.
//   `Eight` — TWO constructors, `n: int, m: string` and `a: int, b: int,
//     c: int` (rows 2 and 3's shape), so the offending formal is the SECOND
//     one and its NAME (`m`) is not its ORDINAL (`2`).
const char* kLib =
    "module L10851; "
    "public class Two "
    "  public constructor(n: int) _n := n; end constructor; "
    "  public constructor(a: int, b: int) _n := a + b; end constructor; "
    "  private _n: int; "
    "end Two; "
    "public class Eight "
    "  public constructor(n: int, m: string) _n := n; _m := m; end constructor; "
    "  public constructor(a: int, b: int, c: int) _n := a; _m := \"x\"; "
    "    end constructor; "
    "  private _n: int; "
    "  private _m: string; "
    "end Eight;";

// The importing module: `body` is the Main() body.
JitResult runImported(const std::string& body) {
    const std::string mainSrc =
        "module M10851; "
        "import System; "
        "import L10851; "
        "public class Program10851 "
        "  public static method Main(): int " + body +
        "    return 0; "
        "  end Main; "
        "end Program10851;";
    return runAotModules({ModuleSource{"L10851", kLib},
                          ModuleSource{"M10851", mainSrc}},
                         "M10851");
}

// The refusal, in the house's own words, naming the FORMAL: the §5.1
// per-argument refusal, spelled as the ONE-MODULE channel spells it.
// `formal` is the parameter's name and `callee` the constructed type's
// spelling.
void refusedNamingFormal(const JitResult& r, const char* formal,
                         const char* callee) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // A compile-time refusal at a REAL source location — not a crash, not a
    // toolchain skip, not an internal error.
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    const std::string expected = std::string("the argument `") + formal +
                                 "` to `new " + callee +
                                 "` has a type that is not implicitly "
                                 "convertible to the target type (\xc2\xa7""5.1)";
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r,
                                                             expected.c_str()));
    // The OLD spelling must be GONE: the §22.6 overload-resolution message
    // must not stand in for the §5.1 refusal (and must not be emitted
    // ALONGSIDE it). Without this the row would also pass on a compiler
    // that emitted BOTH.
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, (std::string("no overload of `new ") + callee +
            "` is applicable").c_str()));
}

}  // namespace

// ROW 1 — the issue's literal repro: an IMPORTED class with TWO
// constructors, called with an argument that only ONE of them binds. §2.8.2
// clause 2: the imported construction is judged as the one-module
// construction is, and REPORTED as it is.
BEZEL_TEST(xmod_imported_new_overload_arg_site_names_formal_10851,
           imported_overloaded_constructor_refusal_names_the_formal_spec_2_8_2_5_1) {
    JitResult r = runImported(
        "    var t: Two := new Two(\"a\"); "
        "    Console.WriteLine(t); ");
    refusedNamingFormal(r, "n", "Two");
}

// ROW 2 — the TWO-FORMAL twin: the offending formal is the SECOND one, and
// its NAME (`m`) is not its ordinal (`2`), so "names the formal" and "names
// the position" are different claims.
BEZEL_TEST(xmod_imported_new_overload_arg_site_names_formal_10851,
           imported_overloaded_constructor_refusal_names_the_formal_not_its_ordinal_spec_2_8_2_5_1) {
    JitResult r = runImported(
        "    var e: Eight := new Eight(1, 5); "
        "    Console.WriteLine(e); ");
    refusedNamingFormal(r, "m", "Eight");
}

// ROW 3 — the same call with the arguments PASSED BY NAME and in the REVERSE
// order (§22.5: "named arguments may appear in any order after positional
// arguments"), so `m` is the FIRST argument and `n` the second: the
// ARGUMENT's position and the FORMAL's ordinal are different things again.
BEZEL_TEST(xmod_imported_new_overload_arg_site_names_formal_10851,
           imported_overloaded_constructor_named_arguments_refusal_names_the_formal_not_the_position_spec_2_8_2_5_1) {
    JitResult r = runImported(
        "    var e: Eight := new Eight(m := 5, n := 1); "
        "    Console.WriteLine(e); ");
    refusedNamingFormal(r, "m", "Eight");
}
