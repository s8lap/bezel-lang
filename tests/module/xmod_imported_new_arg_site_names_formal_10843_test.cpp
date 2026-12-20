// Module — #10843 / §2.8.2 clause 2, §2.8.3 rule 4, §5.1 (v0.363): the
// IMPORTED CONSTRUCTOR channel's §5.1 refusal names the FORMAL PARAMETER,
// exactly as the one-module `new` refusal does.
//
// THE RULES.
//   §2.8.2 (v0.363) clause 2: "An external instantiation behaves identically
//     to a same-module instantiation of the same generic at the same
//     arguments."
//   §2.8.3 (v0.363) rule 4: the program types the same way whichever
//     artifact declared the type.
//   §5.1 (v0.363): the implicit-conversion rule the per-argument check runs.
//   The HOUSE's own twin rule — the one the imported channel's own header
//     states for itself ("the same rule, the same five diagnostic strings,
//     and the same `ce.span.begin` location the local path reports at, so a
//     cross-module rejection stays indistinguishable from the local one — the
//     property #3141 pins and #3173 exists to keep"), and the one #10823
//     enforced for the imported METHOD-call channel.
//
// THE SHAPE (the issue's literal repro). The library declares
//
//     public class Box
//       public constructor(n: int) ...
//
// and the importer calls `new Box("a")`. The argument's type is `string`,
// the formal's is `int`, so §5.1 refuses.
//
// THE DEFECT (MEASURED on the base `r30-c1` @ 7c5039505, REAL modules:
// `bezelc -c lib.bzl -o lib.o` then `bezelc -c app.bzl --import lib.o`). The
// two channels reported the SAME refusal in TWO SPELLINGS:
//
//   imported: "the `new Box`: argument 1 has a type that is not implicitly
//             convertible to the target type (§5.1)"
//   local:    "the argument `n` to `new Box` has a type that is not
//             implicitly convertible to the target type (§5.1)"
//
// The imported channel named a NUMBER; the one-module channel names the
// FORMAL. And the number it named was not even the ARGUMENT's position: the
// imported channel walked the FORMALS (`j` is the formal's index), so with
// the arguments passed BY NAME in reverse order it pointed at an argument
// that was perfectly fine — row 3 below pins exactly that.
//
// The imported channel HAS the formal's name: `sema::formalParamName` reads
// the `ParameterSymbol` the loader reconstructs from the dependency's
// metadata (`ModuleLoader.cpp`'s `convertParams` fills `p->name` from the
// wire). The fix routes the imported constructor channel through the SAME
// formatter #10823 gave the imported method-call channel
// (`argumentSiteWhat`, sema `ExprTypecheck_Calls.cpp`) — one spelling, not
// two.
//
// THE ROWS. All three are RED on the base (the `src/` file reverted to the
// base, the test binary rebuilt, `--no-results-cache`): each asserts the
// FORMAL's name in the refusal, and the base names a NUMBER.
//
//   * row 1 — the issue's literal repro (an IMPORTED class with ONE explicit
//     constructor);
//   * row 2 — the TWO-formal twin: the offending formal is the SECOND one,
//     and its NAME (`m`) is not its ordinal (`2`), so "names the formal" and
//     "names the position" are different claims;
//   * row 3 — the same call with the arguments PASSED BY NAME and in the
//     REVERSE order, so the ARGUMENT's position (`m` is the FIRST argument)
//     and the FORMAL's ordinal (2) are different things again — the base's
//     "argument 2" pointed at the argument that was FINE.
//
// The ONE-MODULE twins of the three rows are NOT gtest rows (lane contract
// §7: a row that is green on the base pins nothing — the one-module channel's
// wording is unchanged by this fix). They travel as conformance-corpus
// candidates in /var/tmp/bezel-scratch/r47-m137-10843/probes/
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
//   `Box` — one explicit constructor, `n: int` (row 1's shape).
//   `Pair` — TWO formals, `n: int` and `m: string` (rows 2 and 3's shape),
//     so the offending formal's NAME is not its ordinal.
const char* kLib =
    "module L10843; "
    "public class Box "
    "  public constructor(n: int) _n := n; end constructor; "
    "  private _n: int; "
    "end Box; "
    "public class Pair "
    "  public constructor(n: int, m: string) _n := n; _m := m; end constructor; "
    "  private _n: int; "
    "  private _m: string; "
    "end Pair;";

// The importing module: `body` is the Main() body.
JitResult runImported(const std::string& body) {
    const std::string mainSrc =
        "module M10843; "
        "import System; "
        "import L10843; "
        "public class Program10843 "
        "  public static method Main(): int " + body +
        "    return 0; "
        "  end Main; "
        "end Program10843;";
    return runAotModules({ModuleSource{"L10843", kLib},
                          ModuleSource{"M10843", mainSrc}},
                         "M10843");
}

// The refusal, in the house's own words, naming the FORMAL. `formal` is the
// parameter's name and `callee` the constructed type's spelling.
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
    // The OLD spelling must be GONE: the ARGUMENT's POSITION is not what the
    // report names any more. Without this the row would also pass on a
    // compiler that emitted BOTH.
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, (std::string("the `new ") + callee + "`: argument ").c_str()));
}

}  // namespace

// ROW 1 — the issue's literal repro: an IMPORTED class with ONE explicit
// constructor, called with an argument the formal does not admit. §2.8.2
// clause 2: the imported construction is judged as the one-module
// construction is, and REPORTED as it is.
BEZEL_TEST(xmod_imported_new_arg_site_names_formal_10843,
           imported_constructor_refusal_names_the_formal_spec_2_8_2_5_1) {
    JitResult r = runImported(
        "    var b: Box := new Box(\"a\"); "
        "    Console.WriteLine(b); ");
    refusedNamingFormal(r, "n", "Box");
}

// ROW 2 — the TWO-formal twin: the offending formal is the SECOND one, and
// its NAME (`m`) is not its ordinal (`2`), so "names the formal" and "names
// the position" are different claims. The base said "argument 2".
BEZEL_TEST(xmod_imported_new_arg_site_names_formal_10843,
           imported_constructor_refusal_names_the_formal_not_its_ordinal_spec_2_8_2_5_1) {
    JitResult r = runImported(
        "    var p: Pair := new Pair(1, 5); "
        "    Console.WriteLine(p); ");
    refusedNamingFormal(r, "m", "Pair");
}

// ROW 3 — the same call with the arguments PASSED BY NAME and in the REVERSE
// order (§22.5: "named arguments may appear in any order after positional
// arguments"), so `m` is the FIRST argument and `n` the second: the
// ARGUMENT's position and the FORMAL's ordinal are different things again.
// The base's "argument 2" pointed at the argument that was FINE (`n := 1`);
// the fix names the formal that is actually wrong (`m`).
BEZEL_TEST(xmod_imported_new_arg_site_names_formal_10843,
           imported_constructor_named_arguments_refusal_names_the_formal_not_the_position_spec_2_8_2_5_1) {
    JitResult r = runImported(
        "    var p: Pair := new Pair(m := 5, n := 1); "
        "    Console.WriteLine(p); ");
    refusedNamingFormal(r, "m", "Pair");
}
