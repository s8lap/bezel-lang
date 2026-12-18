// Regression for #10590: the two SERIALIZATION heads (`ISerializable` /
// `IDeserializable`) decided LESS than every other declaration-less built-in
// head — an INTERFACE candidate and a STDLIB VALUE BUILTIN were ADMITTED at
// `where T: ISerializable` while the SAME candidates were REFUSED at every
// other head (§14.2, v0.363).
//
// THE RULE
// ========
// spec §14.2 (v0.363) *Interface conformance* (docs/Bezel_Language_Spec.md:2643):
//
//   "For an interface I and a candidate type T, T **conforms to** I exactly when
//    one of the following holds:"
//
// and rule 3 (docs/Bezel_Language_Spec.md:2647):
//
//   "3. **T is an interface** that has I in its extension chain — either I is
//    named directly in T's inheritance clause, or T extends an interface that
//    itself conforms to I."
//
// and rule 2 (docs/Bezel_Language_Spec.md:2646), read at the standard
// library's own declaration for the standard library's own value types:
//
//   "2. **T is a record** that lists I (or any interface extending I) in its
//    inheritance clause and declares matching members"
//
// — the stdlib declares every value builtin as a `public record` (§9.7), and
// NONE of them lists a serialization head (stdlib §2.5 / §2.6 / §6.1 / §9.8 /
// §10.0: `public record TimeSpan: IComparable<TimeSpan>, IEquatable<TimeSpan>`
// and no `ISerializable`), so NONE of them conforms.
//
// and spec §14.1 (v0.363) *Instantiation and its site*
// (docs/Bezel_Language_Spec.md:2526):
//
//   "Wherever a rule of this specification fires *at the instantiation site* —
//    ... it fires at every such site"
//
// so the type NAMING site and the type-argument CALL site must AGREE about a
// candidate.
//
// THE DEFECT
// ==========
// The SHARED predicate `candidateConformsToDeclLessBuiltinIface`
// (sema/TypeBoundConformance.hpp) decides the candidate at EVERY declaration-
// less built-in head (`IEnumerable<int>`, `IFormattable`, `IDisposable`, …) —
// and at the two SERIALIZATION heads it DEFERRED two of the three readings, so
// those two heads answered LESS than every other head:
//
//   1. an INTERFACE candidate — §14.2 rule 3's question was not asked, so an
//      interface that does NOT extend the head was ADMITTED;
//   2. a STDLIB VALUE BUILTIN — no stdlib value builtin lists the
//      serialization heads, and the stdlib value builtins ARE records (§9.7),
//      so none of them conforms — yet they were ADMITTED.
//
// MEASURED on the base r30-c1, with the issue's own repro:
//
//   `Repo<IFoo>`     at `where T: ISerializable`    ADMITTED (no diagnostic)
//   `Repo<TimeSpan>` at `where T: ISerializable`    ADMITTED (no diagnostic)
//   `Repo<IFoo>`     at `where T: IEnumerable<int>` REFUSED  (§14.2)
//   `Repo<TimeSpan>` at `where T: IDisposable`     REFUSED  (§14.2)
//
// — the same candidate, opposite verdicts, at heads the specification treats
// alike. A generic BODY bounded `where T: ISerializable` could therefore call
// `value.Serialize(s)` on a candidate that has no such member.
//
// THE FIX
// =======
// `candidateConformsToDeclLessBuiltinIface` now decides the two shapes at the
// two serialization heads the way it decides them at every other head: an
// INTERFACE candidate by §14.2 rule 3 (the head is in the candidate's own
// extension chain) and a STDLIB VALUE BUILTIN by §14.2 rule 2, read at the
// standard library's own declaration. The ONE walk that reads the candidate's
// inheritance clause and its user-base closure reads both, so the two heads
// and the other heads cannot drift.
//
// THE ADMITTING TWINS
// ===================
// A candidate that DOES conform keeps its admission — a record that lists
// `ISerializable`, an interface that extends it, a declaration-less built-in
// generic — and the OTHER heads keep their verdicts. Those twins are GREEN on
// the base and on the tip, so they are not gtest rows (lane contract §7): they
// are harvested into the conformance corpus from this lane's probe directory
// (`corpus-candidates/`).
//
// ORACLE
// ======
// The subject is a COMPILE-TIME rejection, so the oracle is the DIAGNOSTIC:
// each row asserts the exact §14.2 message and that the program did NOT run
// (`runAot` reports a rejection as `ran == false`, and
// `failedAtCompileTimeWithRealLocation` distinguishes a genuine rejection from
// a crash / signal / timeout — tests/support/aot_result_asserts.hpp). There is
// no runtime leg to loop over and no allocation to leak: the program is
// rejected before it is executed.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// True iff some ERROR-severity diagnostic contains `needle`.
bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

}  // namespace

// ============================================================================
// #10590's REPRO A — the issue's own program, VERBATIM: an INTERFACE
// candidate at a `where T: ISerializable` bound, named at the type NAMING site
// (`Repo<IFoo>` in a field type).
//
// §14.2 rule 3: `IFoo` has no `ISerializable` in its extension chain, so it
// does NOT conform, and the bound admits only the substitutions that conform.
// ============================================================================

// per §14.2 rule 3 (v0.363), fix #10590
BEZEL_TEST(serialization_head_candidate_conformance_10590,
           interface_candidate_at_iserializable_bound_is_rejected_14_2) {
    auto r = runAot(R"(
module M;
public interface IFoo
end IFoo;
public class Repo<T> where T: ISerializable
end Repo;
public class Use
  private _r: Repo<IFoo>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `IFoo` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10590's REPRO B — the issue's own program, VERBATIM: a STDLIB VALUE BUILTIN
// (`TimeSpan`) at a `where T: ISerializable` bound.
//
// §14.2 rule 2, read at the standard library's own declaration: the stdlib
// value builtins are RECORDS (§9.7) and `public record TimeSpan:
// IComparable<TimeSpan>, IEquatable<TimeSpan>` (stdlib §2.5) lists no
// serialization head, so `TimeSpan` does NOT conform.
// ============================================================================

// per §14.2 rule 2 (v0.363), stdlib §2.5 (v0.361), fix #10590
BEZEL_TEST(serialization_head_candidate_conformance_10590,
           stdlib_value_builtin_at_iserializable_bound_is_rejected_14_2) {
    auto r = runAot(R"(
module M;
public class Repo<T> where T: ISerializable
end Repo;
public class Use
  private _r: Repo<TimeSpan>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `TimeSpan` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10590's REPRO C — the OTHER head of the serialization vocabulary
// (stdlib §2.14): `where T: IDeserializable`.
//
// The pair is two heads, so a head-aware fix is required: the refusal must
// name the bound the program wrote, and BOTH candidate shapes must be
// refused at it.
// ============================================================================

// per §14.2 rules 2 and 3 (v0.363), stdlib §2.14 / §2.15 (v0.361), fix #10590
BEZEL_TEST(serialization_head_candidate_conformance_10590,
           interface_and_stdlib_candidates_are_rejected_at_ideserializable_14_2) {
    auto r = runAot(R"(
module M;
public interface IFoo
end IFoo;
public class Repo<T> where T: IDeserializable
end Repo;
public class Use
  private _r: Repo<IFoo>?;
  private _s: Repo<TimeSpan>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `IFoo` does not satisfy the constraint "
           "`where T: IDeserializable` (§14.2)"));
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `TimeSpan` does not satisfy the constraint "
           "`where T: IDeserializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10590's REPRO D — the two §14.2 SITES must AGREE (§14.1): the type
// NAMING site (`Repo<IFoo>` in a field type) and the type-argument CALL site
// (`Helper.Make<IFoo>()`).
//
// The row asserts the diagnostic fires TWICE — once per site — so a fix that
// covered only one of the two sites would still be red.
// ============================================================================

// per §14.2 rule 3, §14.1 (v0.363), fix #10590
BEZEL_TEST(serialization_head_candidate_conformance_10590,
           interface_candidate_is_rejected_at_both_serialization_sites_14_2) {
    auto r = runAot(R"(
module M;
public interface IFoo
end IFoo;
public class Helper
  public static method Make<T>(): int where T: ISerializable
    return 1;
  end Make;
end Helper;
public class Repo<T> where T: ISerializable
end Repo;
public class Use
  private _r: Repo<IFoo>?;
end Use;
public class Program
  public static method Main()
    var n := Helper.Make<IFoo>();
    Console.WriteLine(n);
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `IFoo` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    // The NAMING site (`Repo<IFoo>`) and the CALL site
    // (`Helper.Make<IFoo>()`) — two sites, two refusals, one wording.
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                         r,
                         "does not satisfy the constraint "
                         "`where T: ISerializable`"),
                     2);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10590's REPRO E — the STDLIB VALUE BUILTIN at the CALL site.
//
// The stdlib value builtins are records (§9.7) and none of them lists a
// serialization head, so the same refusal lands at the type-argument CALL
// site (§14.1: the rule fires at EVERY instantiation site).
// ============================================================================

// per §14.2 rule 2, §14.1 (v0.363), stdlib §2.5 (v0.361), fix #10590
BEZEL_TEST(serialization_head_candidate_conformance_10590,
           stdlib_value_builtin_is_rejected_at_the_call_site_14_2) {
    auto r = runAot(R"(
module M;
public class Helper
  public static method Make<T>(): int where T: ISerializable
    return 1;
  end Make;
end Helper;
public class Program
  public static method Main()
    var n := Helper.Make<TimeSpan>();
    Console.WriteLine(n);
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `TimeSpan` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
