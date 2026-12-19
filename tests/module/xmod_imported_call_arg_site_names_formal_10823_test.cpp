// Module — #10823 / §2.8.2 clause 2, §5.1 (v0.363): the IMPORTED channel's
// §5.1 report names the FORMAL PARAMETER, exactly as the one-module report
// does.
//
// THE RULES.
//   §2.8.2 (v0.363) clause 2: "An external instantiation behaves identically
//     to a same-module instantiation of the same generic at the same
//     arguments."
//   §5.1 (v0.363): the implicit-conversion rule the per-argument check runs.
//   The HOUSE's own twin rule — the one the imported channel's own header
//     states for itself ("the same rule, the same five diagnostic strings,
//     and the same `ce.span.begin` location the local path reports at, so a
//     cross-module rejection stays indistinguishable from the local one — the
//     property #3141 pins and #3173 exists to keep").
//
// THE SHAPE (the issue's literal repro). The library declares
//
//     public static method H<T>(x: T, f: (T) -> int): int
//
// and the importer calls `Q10823.H(s, Q10823.IdentStr)` with `s: string` and
// `Q10823.IdentStr : (string) -> string`. `T` binds to `string`, so the
// substituted formal is `(string) -> int`, and the method group does not
// convert to it — §5.1 refuses.
//
// THE DEFECT (MEASURED on the base `r30-c1` @ 2efa1a9a5, REAL modules:
// `bezelc -c lib.bzl -o lib.o` then `bezelc --import lib.o -o app.elf
// app.bzl`). The two channels reported the SAME refusal in TWO SPELLINGS:
//
//   imported: "the call to `H`: argument 2 has a type that is not implicitly
//             convertible to the target type (§5.1)"
//   local:    "the argument `f` to call to `H` has a type that is not
//             implicitly convertible to the target type (§5.1)"
//
// The imported channel named the ARGUMENT's POSITION; the one-module channel
// named the FORMAL. §2.8.2 clause 2 asks for ONE behaviour on both sides of
// the boundary, so the imported channel now names the formal through the
// SAME formatter the one-module channel uses (`argumentSiteWhat`, sema
// `ExprTypecheck_Calls.cpp`) — one spelling, not two.
//
// THE ROWS. All three are RED on the base (the `src/` file reverted to the
// base, the test binary rebuilt, `--no-results-cache`): each asserts the
// FORMAL's name in the refusal, and the base names the POSITION.
//
//   * row 1 — the issue's literal repro (an IMPORTED GENERIC's function-typed
//     formal, §14.5 phase 1);
//   * row 2 — the NON-GENERIC twin, so the row set says the defect is not
//     specific to a generic callee;
//   * row 3 — the same call with the arguments PASSED BY NAME and in the
//     REVERSE order, so the argument POSITION and the FORMAL differ: the
//     base names "argument 1" (the position) and the fix names "`f`" (the
//     formal). This is the row that distinguishes "names the formal" from
//     "names the position" outright.
//
// The ONE-MODULE twins of the three rows are NOT gtest rows (lane contract
// §7: a row that is green on the base pins nothing — the one-module channel's
// wording is unchanged by this fix). They travel as conformance-corpus
// candidates in /var/tmp/bezel-scratch/r47-m131-10823/probes/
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
//   `Q10823.H` — the ISSUE's shape: a GENERIC with a function-typed formal,
//     `f: (T) -> int`.
//   `Q10823.Take` — the NON-GENERIC twin, `n: int`.
//   `Q10823.IdentStr` — the METHOD-GROUP (§27.6) argument: a reference formed
//     against the formal's target, `(string) -> string`.
const char* kLib =
    "module L10823; "
    "public static class Q10823 "
    "  public static method H<T>(x: T, f: (T) -> int): int "
    "    return 2; "
    "  end H; "
    "  public static method Take(n: int): int "
    "    return n; "
    "  end Take; "
    "  public static method IdentStr(s: string): string "
    "    return s; "
    "  end IdentStr; "
    "end Q10823;";

// The importing module: `body` is the Main() body.
JitResult runImported(const std::string& body) {
    const std::string mainSrc =
        "module M10823; "
        "import System; "
        "import L10823; "
        "public class Program10823 "
        "  public static method Main(): int " + body +
        "    return 0; "
        "  end Main; "
        "end Program10823;";
    return runAotModules({ModuleSource{"L10823", kLib},
                          ModuleSource{"M10823", mainSrc}},
                         "M10823");
}

// The refusal, in the house's own words, naming the FORMAL. `formal` is the
// parameter's name and `callee` the callee's spelling.
void refusedNamingFormal(const JitResult& r, const char* formal,
                         const char* callee) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // A compile-time refusal at a REAL source location — not a crash, not a
    // toolchain skip, not an internal error.
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    const std::string expected = std::string("the argument `") + formal +
                                 "` to call to `" + callee +
                                 "` has a type that is not implicitly "
                                 "convertible to the target type (\xc2\xa7""5.1)";
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r,
                                                             expected.c_str()));
    // The OLD spelling must be GONE: the argument's POSITION is not what the
    // report names any more. Without this the row would also pass on a
    // compiler that emitted BOTH.
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, (std::string("the call to `") + callee + "`: argument ").c_str()));
}

}  // namespace

// ROW 1 — the issue's literal repro: an IMPORTED GENERIC's function-typed
// formal (§14.5 phase 1), a method group that does not convert to it.
// §2.8.2 clause 2: the imported call is judged as the same-module call is,
// and REPORTED as it is.
BEZEL_TEST(xmod_imported_call_arg_site_names_formal_10823,
           imported_generic_function_typed_formal_refusal_names_the_formal_spec_2_8_2_5_1) {
    JitResult r = runImported(
        "    var s: string := \"a\"; "
        "    Console.WriteLine(Q10823.H(s, Q10823.IdentStr)); ");
    refusedNamingFormal(r, "f", "H");
}

// ROW 2 — the NON-GENERIC twin: the same defect, a callee with no type
// parameter at all. So the row set says the imported report named the
// position for EVERY imported call, not only for a generic one.
BEZEL_TEST(xmod_imported_call_arg_site_names_formal_10823,
           imported_non_generic_call_refusal_names_the_formal_spec_2_8_2_5_1) {
    JitResult r = runImported(
        "    Console.WriteLine(Q10823.Take(\"a\")); ");
    refusedNamingFormal(r, "n", "Take");
}

// ROW 3 — the arguments PASSED BY NAME and in the REVERSE order, so the
// argument POSITION and the FORMAL are DIFFERENT things: `f` is the FIRST
// argument and `x` the second. The base named "argument 1" (the position);
// the fix names "`f`" (the formal). §22.5: "named arguments may appear in
// any order after positional arguments".
BEZEL_TEST(xmod_imported_call_arg_site_names_formal_10823,
           imported_named_arguments_refusal_names_the_formal_not_the_position_spec_2_8_2_5_1) {
    JitResult r = runImported(
        "    var s: string := \"a\"; "
        "    Console.WriteLine(Q10823.H(f := Q10823.IdentStr, x := s)); ");
    refusedNamingFormal(r, "f", "H");
}
