// fix #10486 (spec §14.2 *Interface conformance* rule 5, stdlib §2.8 / §2.9 /
// §9, v0.361): a PRIMITIVE type argument (int, decimal, and every other
// primitive and `string`) at a bound spelled with ANOTHER stdlib type
// (`where S: IComparable<TimeSpan>`, `IEquatable<DateTime>`) is ADMITTED
// silently.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §2.8 (v0.361, line 556): "The stdlib's primitives and `string`
//     conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//     (`Int32: IComparable<int>`, ...); both interfaces are invariant";
//     §2.9 (line 567) says the same of the equality pair. So `int` does NOT
//     satisfy `IComparable<TimeSpan>` — the interfaces are invariant, and no
//     primitive's declaration lists another type's instantiation.
//   * stdlib §9 declares each primitive in RECORD syntax, and §14.2 rule 5
//     reads that same standard-library declaration for a primitive ("stdlib §9
//     declares that type in record syntax, so `int` conforms to
//     `IComparable<int>` ... exactly as clause 2 reads for records"):
//       line 5230  public record Int32: IComparable<int>, IEquatable<int>
//       line 5276  public record Double: IComparable<double>, IEquatable<double>
//       line 5315  public record Float: IComparable<float>, IEquatable<float>
//       line 5357  public record Decimal: IComparable<decimal>, IEquatable<decimal>
//       line 5388  public record Boolean: IEquatable<bool>
//       line 5404  public record Char: IComparable<char>, IEquatable<char>
//       line 5442  public class String: IEnumerable<char>, IComparable<string>, IEquatable<string>
//     Each primitive declares the comparison pair AT ITS OWN TYPE, so the
//     table this fix reads is the standard library's own.
//   * spec §14.1 (v0.361) *Instantiation and its site*: "Wherever a rule of
//     this specification fires at the instantiation site ... this section's
//     constraint checks (§14.2) ... it fires at every such site" — so the
//     constraint is checked at the type NAMING and at the type-argument CALL.
//
// THE DEFECT (issue #10486, MEASURED on r30-c1 = 8bf48e4a1).
//
// #1867's conformance table (`TypeRef::primitiveConformsToBuiltinInstanceIface`)
// answers "does this primitive conform to `IComparable<Q>` / `IEquatable<Q>`?"
// for the case where the bound's ARGUMENT is itself a primitive, and DEFERS
// when the argument is anything else — a named type, a type parameter. That
// deferral is the defect: a bound spelled with another stdlib type left the
// question undecided, so the primitive was admitted.
//
// The sibling fix #8755 (203c51110) closed the same hole for the stdlib VALUE
// builtins (`TimeSpan`, `DateTime`, `Guid`, ...); the PRIMITIVE path is a
// separate branch of the conformance check and was not touched.
//
// MEASURED on the base (r30-c1) — every program below COMPILED with NO
// diagnostic: `int` and `decimal` at `IComparable<TimeSpan>`,
// `IComparable<DateTime>` and `IComparable<Guid>`, and `int` at
// `IEquatable<DateTime>`, at the type-argument CALL site (explicit and
// inferred) and at the type-NAMING site.
//
// ROWS (each RED on the base: the base ADMITS the program):
//   Row 1 — the issue's repro, at the type-argument CALL site.
//   Row 2 — the TYPE-NAMING site (a generic CLASS's constraint, checked at
//           `new Repo<int>()`).
//   Row 3 — the INFERRED call site.
//   Row 4 — the OTHER primitive of the issue's own text (`decimal`) at a
//           stdlib temporal bound.
//   Row 5 — the equality pair (`IEquatable`), which §2.9 governs the same way.
//
// ORACLE NOTE. These rows are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #8755's and
// #10156's, assert the same way). What each row pins is the ONE diagnostic,
// its line:column and its text, and that the program did NOT run: a green
// row here is a row whose program was REJECTED.
//
// The ADMITTING shapes — a primitive at the instantiation its own
// standard-library declaration names (`int` at `IComparable<int>`, `string` at
// `IEquatable<string>`), and the stdlib's static abstractions (`INumber<T>`,
// `IParsable<T>`, stdlib §2.19) — are base-green, so they are
// conformance-corpus CANDIDATES, not gtest rows (lane contract §7); they
// live with their spec sentence under
// `/var/tmp/bezel-scratch/r45-m41-prim-bound/probes/corpus-candidates/`.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The house §14.2 constraint diagnostic, spelled once.
constexpr const char* kConstraintViolation =
    "does not satisfy the constraint `where T: IComparable<TimeSpan>` (\xC2\xA7" "14.2)";

// The same diagnostic for the issue's repro, whose constrained parameter is
// named `S` (the method's own type parameter).
constexpr const char* kConstraintViolationS =
    "does not satisfy the constraint `where S: IComparable<TimeSpan>` (\xC2\xA7" "14.2)";

// The equality pair (stdlib §2.9) — the same rule, the other interface.
constexpr const char* kEquatableViolation =
    "does not satisfy the constraint `where T: IEquatable<DateTime>` (\xC2\xA7" "14.2)";

// The same diagnostic for the row whose bound names the OTHER stdlib temporal
// type — the bound's type argument is what tells the two apart (fix #10454).
constexpr const char* kConstraintViolationDateTime =
    "does not satisfy the constraint `where T: IComparable<DateTime>` (\xC2\xA7" "14.2)";

// The issue's repro, verbatim: `H.F<int>(default(int))` at
// `where S: IComparable<TimeSpan>`. The bound names a stdlib temporal type
// (stdlib §2.5), and `int` conforms to `IComparable<int>` only (stdlib §9).
constexpr const char* kIssueRepro = R"(module M;
public static class H
  public static method F<S>(a: S): int where S: IComparable<TimeSpan>
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F<int>(default(int)));
  end Main;
end Program;
)";

// The same question at the TYPE-NAMING site: a generic CLASS's constraint,
// checked where the class is instantiated with a primitive type argument.
constexpr const char* kNamingSite = R"(module M;
public class Repo<T> where T: IComparable<TimeSpan>
end Repo;
public class Program
  public static method Main()
    var r := new Repo<int>();
    Console.WriteLine("ok");
  end Main;
end Program;
)";

// The INFERRED call site: the type argument is read from the argument's
// static type (`default(int)`), so the constraint is checked with the very
// same primitive (§14.1: the check fires at every instantiation site).
constexpr const char* kInferredSite = R"(module M;
public static class H
  public static method F<S>(a: S): int where S: IComparable<TimeSpan>
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F(default(int)));
  end Main;
end Program;
)";

// The OTHER primitive of the issue's own text (`decimal`), at a stdlib
// temporal bound: stdlib §9 declares `Decimal: IComparable<decimal>,
// IEquatable<decimal>` — its own type only.
constexpr const char* kDecimalSite = R"(module M;
public class Repo<T> where T: IComparable<DateTime>
end Repo;
public class Program
  public static method Main()
    var r := new Repo<decimal>();
    Console.WriteLine("ok");
  end Main;
end Program;
)";

// The equality pair (stdlib §2.9, line 567): the primitives and `string`
// conform to `IEquatable<T>` at their own type only, and the interface is
// invariant — so `int` does not satisfy `IEquatable<DateTime>`.
constexpr const char* kEquatableSite = R"(module M;
public class Repo<T> where T: IEquatable<DateTime>
end Repo;
public class Program
  public static method Main()
    var r := new Repo<int>();
    Console.WriteLine("ok");
  end Main;
end Program;
)";

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 — the issue's repro, at the type-argument CALL site.
//
// Before the fix: the program COMPILED (the conformance table deferred the
// bound's named argument).
//
// The diagnostic lands at the call (line 9, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(primitive_builtin_builtin_bound_10486,
           issue_repro_refuses_a_primitive_at_a_stdlib_typed_bound) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "type argument `int` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolationS));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 2 — the TYPE-NAMING site: a generic CLASS's constraint
// (`where T: IComparable<TimeSpan>`), checked where the class is
// instantiated with a primitive type argument.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the naming (line 6, column 18).
// ---------------------------------------------------------------------------
BEZEL_TEST(primitive_builtin_builtin_bound_10486,
           type_naming_site_refuses_a_primitive) {
    auto r = runAot(kNamingSite);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "type argument `int` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":6:18: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 3 — the INFERRED call site: the type argument is read from the
// argument's static type, so the constraint is checked with the very same
// primitive (§14.1: the check fires at every instantiation site).
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the call (line 9, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(primitive_builtin_builtin_bound_10486,
           inferred_call_site_refuses_a_primitive) {
    auto r = runAot(kInferredSite);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "type argument `int` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolationS));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 4 — the OTHER primitive of the issue's own text (`decimal`), at a stdlib
// temporal bound: stdlib §9 declares `Decimal: IComparable<decimal>,
// IEquatable<decimal>` — its own type only.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the naming (line 6, column 18).
// ---------------------------------------------------------------------------
BEZEL_TEST(primitive_builtin_builtin_bound_10486,
           a_second_primitive_is_refused_at_a_stdlib_typed_bound) {
    auto r = runAot(kDecimalSite);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "type argument `decimal` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolationDateTime));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":6:18: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 5 — the equality pair (stdlib §2.9, line 567): the primitives and
// `string` conform to `IEquatable<T>` at their own type only, and the
// interface is invariant — so `int` does not satisfy `IEquatable<DateTime>`.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the naming (line 6, column 18).
// ---------------------------------------------------------------------------
BEZEL_TEST(primitive_builtin_builtin_bound_10486,
           a_primitive_is_refused_at_the_equality_pair_it_does_not_declare) {
    auto r = runAot(kEquatableSite);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "type argument `int` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kEquatableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":6:18: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
