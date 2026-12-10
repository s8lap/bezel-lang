// fix #10534 (§22.6 *Overloading*, §11.1, §11.2, §5.2, v0.361):
// §22.6's ambiguity report cites the candidate overloads, and the citation
// must be the SUBSTITUTED signature — §22.6 resolves over the substituted
// signatures ("Applicability over the (substituted) signatures", then
// "Exact-match ranking over the applicable candidates").
//
// THE DEFECT. The candidate's name was rendered from the DECLARED parameter
// list, so a member of a generic interface was cited with the interface's OWN
// type-parameter name: `IA<T>.Get(v: T)` was cited `Get(T)`. §11.1 admits a
// generic interface at two or more instantiations, and §11.2 substitutes the
// implementing type's argument for each of the interface's type parameters —
// so ONE declaration read at TWO bounds (`where E: IA<long>, IA<double>`) was
// cited TWICE, with the SAME string. The reader could not tell the two
// candidates apart, and §22.6's own remedy ("adding an explicit cast to an
// argument so that exactly one candidate becomes an exact match") could not
// be applied to them.
//
// THE REPRO (this tree's r30-c1). Two generic interfaces, each with its own
// type parameter named `T`, bounded at two different arguments
// (`where E: IA<long>, IB<double>`): the two `Get` members are read at their
// OWN bounds, so the ranking sees `Get(long)` against `Get(double)` — and the
// citation must say so.
//
// MEASURED on `r30-c1` (7015bada8), `build/bezelc -c`:
//   base : "ambiguous call to `Get` ... candidates:\n  Get(T)\n  Get(T)"
//   fix  : "ambiguous call to `Get` ... candidates:\n  Get(long)\n  Get(double)"
//
// Probes: /var/tmp/bezel-scratch/r45-m80-ambiguity-report/probes/.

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

// Two generic interfaces bounded at two different arguments. `int -> long`
// and `int -> double` are co-equal implicit conversions (§5.1), so neither
// candidate is unambiguously better (§22.6) and the call is a compile error.
const char kTwoGenericBounds[] = R"(
module M;
interface IA<T>
  method Get(v: T): int;
end IA;
interface IB<T>
  method Get(v: T): int;
end IB;
class Impl: IA<long>, IB<double>
  public constructor() end constructor;
  public method Get(v: long): int return 1; end Get;
  public method Get(v: double): int return 2; end Get;
end Impl;
class Prog
  public static method D<E>(e: E): int where E: IA<long>, IB<double>
    var i: int := 5;
    return e.Get(i);
  end D;
  public static method Main(): int
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
    return 0;
  end Main;
end Prog;
)";

// ONE generic bound and ONE non-generic bound: the substitution is
// PER-CANDIDATE, so only the generic candidate's citation changes.
const char kOneGenericOnePlain[] = R"(
module M;
interface IA<T>
  method Get(v: T): int;
end IA;
interface IB
  method Get(v: double): int;
end IB;
class Impl: IA<long>, IB
  public constructor() end constructor;
  public method Get(v: long): int return 1; end Get;
  public method Get(v: double): int return 2; end Get;
end Impl;
class Prog
  public static method D<E>(e: E): int where E: IA<long>, IB
    var i: int := 5;
    return e.Get(i);
  end D;
  public static method Main(): int
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
    return 0;
  end Main;
end Prog;
)";

}  // namespace

// §22.6: the two cited candidates must be TELLABLE APART. Before the fix
// both were spelled `Get(T)` — the interface's own type parameter — so the
// reader could not tell which candidate was which, and §22.6's remedy (an
// explicit cast on the argument) could not be applied to them.
BEZEL_TEST(overload_candidate_substituted_spelling_10534,
           bound_interface_candidates_cite_substituted_types_spec_22_6) {
    auto r = runAot(kTwoGenericBounds);
    const std::string m = ambiguityMessage(r);
    BEZEL_EXPECT_TRUE(has(m, "ambiguous call to `Get`"));
    BEZEL_EXPECT_TRUE(has(m, "\n  Get(long)\n"));
    BEZEL_EXPECT_TRUE(has(m, "\n  Get(double)\n"));
    // The unsubstituted spelling must NOT survive: it was the defect.
    BEZEL_EXPECT_FALSE(has(m, "\n  Get(T)\n"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// The substitution is PER-CANDIDATE: a candidate whose declaring type is not
// generic keeps its declared spelling, while the generic one is cited at its
// bound's argument.
BEZEL_TEST(overload_candidate_substituted_spelling_10534,
           only_the_generic_candidate_is_substituted_spec_22_6) {
    auto r = runAot(kOneGenericOnePlain);
    const std::string m = ambiguityMessage(r);
    BEZEL_EXPECT_TRUE(has(m, "ambiguous call to `Get`"));
    BEZEL_EXPECT_TRUE(has(m, "\n  Get(long)\n"));
    BEZEL_EXPECT_TRUE(has(m, "\n  Get(double)\n"));
    BEZEL_EXPECT_FALSE(has(m, "\n  Get(T)\n"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
