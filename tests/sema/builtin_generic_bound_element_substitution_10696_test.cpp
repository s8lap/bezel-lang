// fix #10696 (spec §14.2 *Interface conformance* rule 1, §14.1 *Instantiation
// and its site*, stdlib §4.1 / §4.4 / §4.12, v0.361): a BUILT-IN GENERIC's
// ELEMENT TYPE is not substituted when a bound's conformance is checked, so
// `Repo<Array<string>>` is ADMITTED at `where T: IEnumerable<int>`.
//
// THE RULE
// ========
// spec §14.2 (v0.361) *Interface conformance* (docs/Bezel_Language_Spec.md):
//
//   "1. **T is a class** that lists I (or any interface extending I) in its
//    inheritance clause, that inherits from a class which conforms to I, or
//    that conforms **implicitly** — every class conforms to `IDisposable`
//    without listing it ..."
//
// and *Type-parameter bounds*:
//
//   "`where T: IFoo` admits exactly the substitutions for which T conforms to
//    `IFoo` per the rule above."
//
// The rule reads what the candidate LISTS, and §14.1 (*Instantiation and its
// site*) makes the reading exact:
//
//   "An **instantiation** of a generic declaration is the constructed type or
//    constructed member obtained by substituting type arguments for its type
//    parameters."
//
// The standard library's own declaration of the candidate (stdlib §4.4) is
//
//   "public class Array<T>: IList<T>, ICollectionLiteralTarget<Array<T>, T>"
//
// — so `Array<string>` lists `IList<string>`, and `IList<T>` extends
// `IReadOnlyList<T>` and `ICollection<T>`, which extend
// `IReadOnlyCollection<T>`, which extends `IEnumerable<T>` (stdlib §4.1,
// §4.12). The instantiation `Array<string>` therefore reaches
// `IEnumerable<string>` and NO other instantiation of that head: the element
// type rides the extension edge. `IEnumerable<int>` is a different
// instantiation, so `Array<string>` does NOT conform to it.
//
// THE DEFECT
// ==========
// A built-in generic has NO user declaration, so §14.2 rule 1 has no
// inheritance clause to read — the compiler's own tables answer the question.
// The USER path substitutes the element type correctly (a user class listing
// `IEnumerable<char>` is refused at `where T: IEnumerable<int>` — #10532), but
// the BUILT-IN path did not: `Array<string>` was ADMITTED at that bound,
// while a user class with the same declaration was refused.
//
// MEASURED on the base (r30-c1, b9b12f4e2), with the issue's own repro:
//
//   `Repo<Array<string>>` at `where T: IEnumerable<int>`
//       ACCEPTED (no diagnostic) — WRONG
//   `Repo<Array<int>>`    at `where T: IEnumerable<int>`
//       ACCEPTED (no diagnostic) — RIGHT (stdlib §4.4 / §4.12)
//
// The FIX reads the built-in generic's declared hierarchy AT THE
// INSTANTIATION (the compiler's own model of the standard library's
// collection-to-interface relation, sema/BuiltinInterfaceAncestors.hpp) and
// compares it with the bound by the SAME function the user-declared
// candidate's arm reads (`builtinIfaceArgsMatch`), so the two §14.2 sites
// read ONE answer and the two paths cannot drift.
//
// THE ROWS
// ========
// Four REJECT rows, each RED on the base (the program compiled with NO
// diagnostic) and GREEN with the fix (the §14.2 diagnostic fires at the
// instantiation site, naming the constraint and the section).
//
//   Row 1 — the issue's own repro, at the TYPE-NAMING site (a nullable
//           field, the issue's own spelling).
//   Row 2 — the NON-NULLABLE form of the same instantiation (an `owned`
//           field assigned in a constructor) — the two spellings must not
//           take different paths.
//   Row 3 — the type-argument CALL site, the same bound read through a
//           generic method's own `where` clause.
//   Row 4 — the OTHER built-in generic: `Set<string>` at the same bound.
//
// THE ADMITTING TWINS are GREEN on the base, so they are NOT gtest rows
// (lane contract §7): they are left in this lane's probe directory under
// `corpus-candidates/` for the harvest lane. The corpus ALREADY pins the two
// of them that matter most — `s14_2_9709` (`Array<int>` at
// `where T: IEnumerable<int>`) and `s14_2_9710` (a class that lists
// `IList<int>` at the same bound) — and both must keep passing.
//
// ORACLE NOTE. These rows are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak. Every row's program LOOPS 200 times and prints on each
// turn, so "the program did not run" is an observation and not a tautology: a
// wrongly-admitted program would print 200 lines.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §14.2 refusal, spelled once: the constraint, the section it names, and
// the type argument the compiler blames.
constexpr const char* kConstraintViolation =
    "does not satisfy the constraint `where T: IEnumerable<int>` (\xC2\xA7"
    "14.2)";

// True iff some ERROR-severity diagnostic contains `needle`.
bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// The refusal: the §14.2 diagnostic fires at the instantiation site, the
// program never runs, and it prints nothing at all.
void expectRefused(const JitResult& r, const std::string& typeArgument,
                   const std::string& location, int expectedCount) {
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `" + typeArgument + "` "));
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, location));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    expectedCount);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "");
}

}  // namespace

// ============================================================================
// Row 1 — the issue's own repro at the TYPE-NAMING site: `Repo<Array<string>>`
// at `where T: IEnumerable<int>`.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix (the §14.2 diagnostic fires at the instantiation site, line 6).
// ============================================================================

// per §14.2 rule 1 and §14.1 *Instantiation and its site* (v0.361), stdlib
// §4.4 / §4.1 / §4.12, fix #10696
BEZEL_TEST(builtin_generic_bound_element_substitution_10696,
           naming_site_refuses_an_array_of_string_at_an_ienumerable_int_bound) {
    auto r = runAot(R"(module Conf;
import System;
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<Array<string>>?;
end Use;
public class Program
  public static method Main(): int
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    expectRefused(r, "Array<string>", ":6:15: ", 1);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// Row 2 — the NON-NULLABLE spelling of the same instantiation: an `owned`
// field of type `Repo<Array<string>>`, assigned in a constructor. The
// nullable and the non-nullable spelling must not take different paths.
//
// The diagnostic fires at the field's declaration (line 8) and again at the
// `new` that fills it (line 10) — the same constraint, read twice.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix.
// ============================================================================

// per §14.2 rule 1 and §14.1 *Instantiation and its site* (v0.361), stdlib
// §4.4 / §4.1 / §4.12, fix #10696
BEZEL_TEST(builtin_generic_bound_element_substitution_10696,
           naming_site_refuses_an_array_of_string_at_a_non_nullable_field) {
    auto r = runAot(R"(module Conf;
import System;
public class Repo<T> where T: IEnumerable<int>
  public constructor()
  end constructor;
end Repo;
public class Use
  private owned _r: Repo<Array<string>>;
  public constructor()
    _r := new Repo<Array<string>>();
  end constructor;
end Use;
public class Program
  public static method Main(): int
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    expectRefused(r, "Array<string>", ":8:21: ", 2);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// Row 3 — the type-argument CALL site: the same bound read through a generic
// method's own `where` clause (§14.5 *Constraints* reads a generic method's
// `where` clause after substitution). §14.1 requires the two sites to agree.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix (the diagnostic fires at the call, line 10).
// ============================================================================

// per §14.2 rule 1 and §14.1 *Instantiation and its site* (v0.361), stdlib
// §4.4 / §4.1 / §4.12, fix #10696
BEZEL_TEST(builtin_generic_bound_element_substitution_10696,
           call_site_refuses_an_array_of_string_at_an_ienumerable_int_bound) {
    auto r = runAot(R"(module Conf;
import System;
public class Helpers
  public static method Make<T>(): int where T: IEnumerable<int>
    return 0;
  end Make;
end Helpers;
public class Program
  public static method Main(): int
    var n := Helpers.Make<Array<string>>();
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    expectRefused(r, "Array<string>", ":10:14: ", 1);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// Row 4 — the OTHER built-in generic: `Set<string>` at the same bound.
// stdlib §4.6 declares `Set<T>: ICollection<T>`, and `ICollection<T>` extends
// `IReadOnlyCollection<T>`, which extends `IEnumerable<T>` (stdlib §4.1,
// §4.12) — so the instantiation `Set<string>` reaches `IEnumerable<string>`
// and no other instantiation of that head.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix.
// ============================================================================

// per §14.2 rule 1 and §14.1 *Instantiation and its site* (v0.361), stdlib
// §4.6 / §4.1 / §4.12, fix #10696
BEZEL_TEST(builtin_generic_bound_element_substitution_10696,
           naming_site_refuses_a_set_of_string_at_an_ienumerable_int_bound) {
    auto r = runAot(R"(module Conf;
import System;
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<Set<string>>?;
end Use;
public class Program
  public static method Main(): int
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    expectRefused(r, "Set<string>", ":6:15: ", 1);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
