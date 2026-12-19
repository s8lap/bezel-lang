// Module — #10832 / §14.5 phase 3, §2.8.2 clause 2 (v0.363): the IMPORTED
// channel runs §14.5 phase 3's heterogeneous-collection-literal inference
// check, and reports it in the LOCAL channel's exact words.
//
// THE RULES.
//   §14.5 (v0.363) phase 3: a type argument that no argument binds is a
//   compile error; and the #4895 rework-redo's classifier: a collection
//   literal at a T-mentioning argument position whose elements do not all
//   share a single DETERMINED type can neither BIND T nor be safely coerced
//   against it.
//   §2.8.2 (v0.361) clause 2: "An external instantiation behaves identically
//   to a same-module instantiation of the same generic at the same arguments."
//
// THE SHAPE (the issue's literal repro, corpus candidate `s14_5_9003` from
// the rev-m125 review of #10821). The library declares
//
//     public static method K<T>(xs: Array<T>, y: T): int
//
// and the importer calls `Q10832.K(["a", 1], 2)` — a HETEROGENEOUS literal
// (a `string` element and an `int` element) at a T-mentioning argument
// position.
//
// THE DEFECT (MEASURED on the base `r30-c1` @ 56532d8a9, on a REAL two-module
// build — `bezelc -c lib.bzl` then `bezelc --import lib.o app.bzl`). The
// ONE-module twin is REFUSED with the LOCAL channel's phase-3 report:
//
//     cannot infer the type argument `T` of `K`'s call — phase 3 of §14.5: a
//     collection literal at a T-mentioning argument position has elements that
//     do not all share a single determined type, so it cannot safely bind or
//     be coerced against `T` (§14.5, §15.4, v0.307)
//
// while across the boundary the SAME program is REFUSED with the §5.1
// ELEMENT report — "the collection-literal element has a type that is not
// implicitly convertible to the target type (§5.1)" — because the imported
// channel ran only the §15.4 element check (#10821) and had no phase-3 check
// of its own. Two channels, two rules, one program.
//
// THE FIX. The phase-3 check is now ONE helper
// (`checkPhase3CollectionLiteralInference`) that BOTH channels call — the
// local channel's own inline block became a call to it, and the imported
// channel calls it before its per-argument loop, so the phase-3 report wins
// over the §5.1 element report exactly as it does locally.
//
// THE ROWS. All three are RED on the base (the `src/` files reverted to the
// base, the test binary rebuilt, `--no-results-cache`): each is refused by
// the base with the §5.1 ELEMENT report — or, for the third, ADMITTED by the
// base — where the fix refuses it with the ONE-MODULE diagnostic.
//
// The one-module twins of the rows, and the ADMITTING twins (a literal whose
// elements DO share a type), are NOT gtest rows (lane contract §7: a row
// that is green on the base pins nothing): they travel as
// conformance-corpus candidates in
// /var/tmp/bezel-scratch/r47-m133-10832/probes/corpus-candidates/.

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot / runAotModules
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

// The imported library — the ISSUE's shape: `xs: Array<T>` is the collection
// formal and `y: T` binds `T` from the SECOND argument.
const char* kLib =
    "module L10832; "
    "public static class Q10832 "
    "  public static method K<T>(xs: Array<T>, y: T): int "
    "    return 7; "
    "  end K; "
    "end Q10832;";

// The same class, for the ONE-MODULE twin (the local channel's report).
const char* kOneModuleLib =
    "public static class Q10832 "
    "  public static method K<T>(xs: Array<T>, y: T): int "
    "    return 7; "
    "  end K; "
    "end Q10832;";

// The LOCAL channel's phase-3 report, verbatim — the text the imported
// channel must now draw too (§2.8.2 clause 2: the same rule, in the same
// words). The em dash and the section sign are spelled as escapes so the
// file's own encoding cannot drift from the compiler's.
const char* kPhase3Report =
    "cannot infer the type argument `T` of `K`'s call \xe2\x80\x94 phase 3 of "
    "\xc2\xa7""14.5: a collection literal at a T-mentioning argument position "
    "has elements that do not all share a single determined type, so it "
    "cannot safely bind or be coerced against `T` (\xc2\xa7""14.5, "
    "\xc2\xa7""15.4, v0.307)";

// The §5.1 ELEMENT report — what the imported channel drew INSTEAD. It must
// not appear for these rows any more.
const char* kElementReport =
    "the collection-literal element has a type that is not implicitly "
    "convertible to the target type (\xc2\xa7""5.1)";

JitResult runMain(const std::string& mainBody) {
    const std::string mainSrc =
        "module M10832; "
        "import System; "
        "import L10832; "
        "public class Program10832 "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program10832;";
    return runAotModules({ModuleSource{"L10832", kLib},
                          ModuleSource{"M10832", mainSrc}},
                         "M10832");
}

// The ONE-MODULE twin: the character-identical program with the library
// declared in the SAME module — the local channel's own verdict, which the
// imported channel must match.
JitResult runOneModule(const std::string& mainBody) {
    const std::string src =
        std::string("module M10832b; import System; ") + kOneModuleLib +
        "public class Program10832b "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program10832b;";
    return runAot(src);
}

// The refusal the imported channel must now draw: the phase-3 report, and
// NOT the §5.1 element report.
void refusedByPhase3Inference(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kPhase3Report));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, kElementReport));
}

}  // namespace

// ROW 1 — the issue's literal repro: a HETEROGENEOUS collection literal at
// an IMPORTED generic's T-mentioning argument position. The imported channel
// must draw the LOCAL channel's phase-3 report, and the one-module twin
// must draw the very same text (§2.8.2 clause 2).
// Base: refused with the §5.1 ELEMENT report instead.
BEZEL_TEST(module_imported_generic_heterogeneous_literal_10832,
           the_imported_channel_reports_the_phase_3_inference_failure_in_the_local_channels_words) {
    const std::string body = "    Console.WriteLine(Q10832.K([\"a\", 1], 2)); ";
    JitResult r = runMain(body);
    refusedByPhase3Inference(r);
    // The one-module twin draws the SAME text — the cross-module twin
    // property §2.8.2 clause 2 asks for, asserted inside this row so the
    // row stays RED on the base (the base's imported arm draws the §5.1
    // element report instead).
    JitResult one = runOneModule(body);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(one));
    BEZEL_EXPECT_FALSE(one.ran);
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(one, kPhase3Report));
}

// ROW 2 — the SAME shape with the arguments REORDERED by name (§22.5: a
// named argument binds the parameter it names, whatever its written
// position). The imported channel must pair the literal with the formal it
// binds, so the phase-3 report stands.
// Base: refused with the §5.1 ELEMENT report instead.
BEZEL_TEST(module_imported_generic_heterogeneous_literal_10832,
           a_named_argument_reordering_binds_the_literal_to_the_same_formal_across_the_boundary) {
    const std::string body =
        "    Console.WriteLine(Q10832.K(xs := [\"a\", 1], y := 2)); ";
    JitResult r = runMain(body);
    refusedByPhase3Inference(r);
}

// ROW 3 — the ORIGINAL #4895 arm (a): NO argument binds T at all — every
// T-mentioning argument is a non-binding collection literal. The one-module
// twin is refused with the phase-3 report; across the boundary the base
// refused it too, but with a DIFFERENT rule — the imported channel had no
// §14.5 phase-3 check to decide it, so the verdict came from a later pass
// ("a collection literal `[...]` cannot target the imported parameter type
// here", the §15.4 target-admissibility arm of codegen). The fix refuses it
// in SEMA, with the phase-3 report, as the one-module twin already did.
// Base: REFUSED — but by the §15.4 target arm, not by §14.5 phase 3.
BEZEL_TEST(module_imported_generic_heterogeneous_literal_10832,
           two_non_binding_literals_leave_the_type_argument_unbound_across_the_boundary) {
    const std::string body = "    Console.WriteLine(Q10832.K([], [])); ";
    JitResult r = runMain(body);
    refusedByPhase3Inference(r);
}
