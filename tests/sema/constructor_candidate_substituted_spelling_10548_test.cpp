// fix #10548 (§22.6 *Overloading*, §14.1, §5.2, v0.361):
// §22.6's ambiguity report cites the candidate overloads, and the citation
// must be the SUBSTITUTED signature — §22.6 resolves over the substituted
// signatures ("Applicability over the (substituted) signatures", then
// "Exact-match ranking over the applicable candidates").
//
// THE DEFECT. The CONSTRUCTOR candidate's name was rendered from the DECLARED
// parameter list, so a constructor of a generic class was cited with the
// class's OWN type-parameter name: `Box<T>.constructor(v: T)` was cited
// `new Box(T)`. The ranking had graded the argument against the SUBSTITUTED
// signature (§14.1 puts the class's own type arguments in the class's type
// parameters), so the cited candidate was not the signature the ranking used:
// the reader could not tell WHICH candidate the ranking compared, and §22.6's
// own remedy — "adding an explicit cast to an argument so that exactly one
// candidate becomes an exact match" — could not be applied to it.
//
// The sibling #10534 fixed the METHOD site (a member of a generic interface
// read at a bound was cited `Get(T)`); this is the CONSTRUCTOR site, and the
// two now render a candidate through ONE helper
// (`paramSpellingForSignature`), so the two paths cannot drift apart.
//
// THE REPRO (this tree's r30-c1). One generic class with two constructors,
// one of which takes the class's own type parameter, instantiated at one
// argument: `int -> double` and `int -> long` are co-equal implicit
// conversions (§5.1), so neither candidate is unambiguously better (§22.6)
// and the call is a compile error.
//
// MEASURED on `r30-c1` (21296377f), `build/bezelc -c`:
//   base : "ambiguous call to `new Box` ... candidates:\n  new Box(T)\n  new Box(long)"
//   fix  : "ambiguous call to `new Box` ... candidates:\n  new Box(double)\n  new Box(long)"
//
// Probes: /var/tmp/bezel-scratch/r45-m104-ctor-ambiguity-report/probes/.

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The §22.6 ambiguity diagnostic, or the empty string when the call was not
// refused for ambiguity.
std::string ambiguityMessage(const JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find("ambiguous call to") != std::string::npos)
            return d.message;
    return "";
}

bool has(const std::string& s, const std::string& needle) {
    return s.find(needle) != std::string::npos;
}

// The issue's LITERAL repro. `Box<T>`'s PRIMARY candidate takes the class's
// own type parameter `T`; read at the instantiation `Box<double>` (§14.1) it
// takes a `double`. The second candidate takes a `long` either way. The `int`
// argument `5` widens to `double` and to `long` equally (§5.1), so the call
// is ambiguous (§22.6) and the two candidates must be told apart.
const char kGenericCtorCandidates[] = R"(
module M;
class Box<T>
  public constructor(v: T) end constructor;
  public constructor(v: long) end constructor;
end Box;
class Prog
  public static method Main(): int
    using var a := new Box<double>(5);
    Console.WriteLine(a);
    return 0;
  end Main;
end Prog;
)";

// The same shape with the type parameter named something else: the citation
// must carry the INSTANTIATION's argument, not the parameter's NAME, so the
// name of the class's type parameter is irrelevant to it.
const char kOtherParamName[] = R"(
module M;
class Cell<E>
  public constructor(v: E) end constructor;
  public constructor(v: long) end constructor;
end Cell;
class Prog
  public static method Main(): int
    using var a := new Cell<double>(5);
    Console.WriteLine(a);
    return 0;
  end Main;
end Prog;
)";

// The PRIMARY-constructor candidate site: a class with positional fields
// (the primary constructor, §22.10) and a body constructor. The primary's
// parameter is the class's own type parameter, so it too must be cited at the
// instantiation.
//
// This program ALSO reports §22.10's "must chain to another constructor via
// `this(...)`" for the body constructor — a pre-existing, unrelated
// diagnostic of this shape. The row asserts on the §22.6 ambiguity
// diagnostic, which the same call reports.
const char kPrimaryCtorCandidate[] = R"(
module M;
class PBox<T>(v: T)
  public constructor(w: long) end constructor;
end PBox;
class Prog
  public static method Main(): int
    using var a := new PBox<double>(5);
    Console.WriteLine(a);
    return 0;
  end Main;
end Prog;
)";

}  // namespace

// §22.6: the cited candidates must be TELLABLE APART, and each must be the
// signature the ranking graded the argument against. Before the fix the first
// candidate was spelled `new Box(T)` — the class's own type parameter — so
// the reader could not tell which candidate was the `double` one, and
// §22.6's remedy (an explicit cast on the argument) could not be applied to
// it.
BEZEL_TEST(constructor_candidate_substituted_spelling_10548,
           generic_ctor_candidates_cite_the_instantiation_spec_22_6) {
    auto r = runAot(kGenericCtorCandidates);
    const std::string m = ambiguityMessage(r);
    BEZEL_EXPECT_TRUE(has(m, "ambiguous call to `new Box`"));
    BEZEL_EXPECT_TRUE(has(m, "\n  new Box(double)\n"));
    BEZEL_EXPECT_TRUE(has(m, "\n  new Box(long)\n"));
    // The unsubstituted spelling must NOT survive: it was the defect.
    BEZEL_EXPECT_FALSE(has(m, "\n  new Box(T)\n"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// The citation carries the INSTANTIATION's argument, not the class's type
// parameter's NAME: renaming the parameter (`T` -> `E`) changes nothing.
BEZEL_TEST(constructor_candidate_substituted_spelling_10548,
           the_citation_is_the_instantiation_not_the_parameter_name_spec_22_6) {
    auto r = runAot(kOtherParamName);
    const std::string m = ambiguityMessage(r);
    BEZEL_EXPECT_TRUE(has(m, "ambiguous call to `new Cell`"));
    BEZEL_EXPECT_TRUE(has(m, "\n  new Cell(double)\n"));
    BEZEL_EXPECT_TRUE(has(m, "\n  new Cell(long)\n"));
    BEZEL_EXPECT_FALSE(has(m, "\n  new Cell(E)\n"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// The PRIMARY constructor's candidate is cited at the instantiation too —
// the primary's parameter list is the class's positional fields, and §14.1
// puts the class's own type arguments in the class's type parameters.
BEZEL_TEST(constructor_candidate_substituted_spelling_10548,
           primary_ctor_candidate_cites_the_instantiation_spec_22_6) {
    auto r = runAot(kPrimaryCtorCandidate);
    const std::string m = ambiguityMessage(r);
    BEZEL_EXPECT_TRUE(has(m, "ambiguous call to `new PBox`"));
    BEZEL_EXPECT_TRUE(has(m, "\n  new PBox(double) (primary constructor)\n"));
    BEZEL_EXPECT_TRUE(has(m, "\n  new PBox(long)\n"));
    BEZEL_EXPECT_FALSE(has(m, "\n  new PBox(T)\n"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
