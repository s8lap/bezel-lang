// fix #10708 (spec §14.2 *Interface conformance* rule 1, §14.1 *Instantiation
// and its site*, stdlib §4.8 / §4.17, v0.361): an ARITY-2 built-in generic
// (`Dictionary<K,V>`) is ADMITTED at ANY declaration-less built-in interface
// bound, because the compiler's collection-to-interface table models only the
// arity-1 built-ins.
//
// THE RULE
// ========
// spec §14.2 (v0.361) *Interface conformance*:
//
//   "1. **T is a class** that lists I (or any interface extending I) in its
//    inheritance clause, that inherits from a class which conforms to I, or
//    that conforms **implicitly** ..."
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
// The standard library's own declaration of the arity-2 map (stdlib §4.8) is
//
//   "public class Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>"
//
// — so `Dictionary<int, int>` lists `ICollection<DictionaryEntry<int, int>>`,
// which extends `IReadOnlyCollection<DictionaryEntry<int, int>>`, which
// extends `IEnumerable<DictionaryEntry<int, int>>` (stdlib §4.1, §4.12). The
// instantiation `Dictionary<int, int>` therefore reaches
// `IEnumerable<DictionaryEntry<int, int>>` and NO other instantiation of that
// head: the ELEMENT TYPE rides the extension edge, and it is the CONSTRUCTED
// `DictionaryEntry<K, V>` — NOT `K` and NOT `V`. `IEnumerable<int>` is a
// DIFFERENT instantiation, so `Dictionary<int, int>` does NOT conform to it.
//
// stdlib §4.17 declares the ordered sibling the same way —
// "public class SortedDictionary<K, V>: IReadOnlyCollection<DictionaryEntry<K,
// V>>" — so it reaches the read-only chain and no other instantiation either.
//
// THE DEFECT
// ==========
// A built-in generic has NO user declaration, so §14.2 rule 1 has no
// inheritance clause to read — the compiler's own tables answer the question.
// The USER path substitutes the element type correctly (a user class listing
// `IEnumerable<char>` is refused at `where T: IEnumerable<int>` — #10532), and
// so does the ARITY-1 built-in path (`Array<string>` is refused at the same
// bound — #10696), but the ARITY-2 path did not: the compiler's model of the
// standard library's collection-to-interface relation
// (`builtinInterfaceAncestors`, sema/BuiltinInterfaceAncestors.hpp) modelled
// the arity-1 built-ins ONLY — its own header said so — so the §14.2 arm that
// #10696 added had NO hierarchy to read for `Dictionary<K,V>`, DEFERRED the
// question, and the naming site read the deferral as ADMISSION.
//
// MEASURED on the base (r30-c1, 0e6959780), with the issue's own repro:
//
//   `Repo<Dictionary<int, int>>` at `where T: IEnumerable<int>`
//       ACCEPTED (no diagnostic) — WRONG
//   `Repo<SortedDictionary<int, int>>` at `where T: IEnumerable<int>`
//       ACCEPTED (no diagnostic) — WRONG
//
// THE FIX models the arity-2 built-in maps in the ONE table that models the
// standard library's collection-to-interface relation, with the element type
// the standard library's own declaration carries, substituted per §14.1 — and
// compares the INSTANTIATION by NAME, at the head and at every nested
// argument, so the map's `DictionaryEntry<int, int>` element is not confused
// with a bound that spells a different declaration-less head.
//
// THE ROWS
// ========
// Three REJECT rows, each RED on the base (the program compiled with NO
// diagnostic) and GREEN with the fix (the §14.2 diagnostic fires at the
// instantiation site, naming the constraint and the section).
//
//   Row 1 — the issue's own repro, at the TYPE-NAMING site (a nullable
//           field, the issue's own spelling).
//   Row 2 — the ORDERED sibling: `SortedDictionary<int, int>` at the same
//           bound (stdlib §4.17).
//   Row 3 — the type-argument CALL site, the same bound read through a
//           generic method's own `where` clause (§14.1 requires the two
//           sites to agree).
//
// THE ADMITTING TWINS are GREEN on the base, so they are NOT gtest rows
// (lane contract §7): they are left in this lane's probe directory under
// `corpus-candidates/` for the harvest lane. The twins are the CONFORMING
// instantiation (`Dictionary<int, int>` at
// `where T: IEnumerable<DictionaryEntry<int, int>>` — ADMITTED) and the
// DIFFERENT-ELEMENT twin (`Dictionary<int, int>` at
// `where T: IEnumerable<DictionaryEntry<string, string>>` — REFUSED, the
// element types differ), beside the arity-1 twins that must not move
// (`Array<int>` ADMITTED, `Array<string>` REFUSED).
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
// Row 1 — the issue's own repro at the TYPE-NAMING site: `Repo<Dictionary<int,
// int>>` at `where T: IEnumerable<int>`.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix (the §14.2 diagnostic fires at the instantiation site, line 6).
// ============================================================================

// per §14.2 rule 1 and §14.1 *Instantiation and its site* (v0.361), stdlib
// §4.8 / §4.1 / §4.12, fix #10708
BEZEL_TEST(builtin_generic_arity2_bound_element_substitution_10708,
           naming_site_refuses_a_dictionary_of_int_at_an_ienumerable_int_bound) {
    auto r = runAot(R"(module Conf;
import System;
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<Dictionary<int, int>>?;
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
    expectRefused(r, "Dictionary<int, int>", ":6:15: ", 1);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// Row 2 — the ORDERED sibling: `SortedDictionary<int, int>` at the same bound.
//
// stdlib §4.17 declares `public class SortedDictionary<K, V>:
// IReadOnlyCollection<DictionaryEntry<K, V>>`, and
// `IReadOnlyCollection<T>` extends `IEnumerable<T>` (stdlib §4.1, §4.12) — so
// the instantiation `SortedDictionary<int, int>` reaches
// `IEnumerable<DictionaryEntry<int, int>>` and no other instantiation of that
// head.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix.
// ============================================================================

// per §14.2 rule 1 and §14.1 *Instantiation and its site* (v0.361), stdlib
// §4.17 / §4.1 / §4.12, fix #10708
BEZEL_TEST(builtin_generic_arity2_bound_element_substitution_10708,
           naming_site_refuses_a_sorted_dictionary_of_int_at_an_ienumerable_int_bound) {
    auto r = runAot(R"(module Conf;
import System;
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<SortedDictionary<int, int>>?;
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
    expectRefused(r, "SortedDictionary<int, int>", ":6:15: ", 1);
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
// §4.8 / §4.1 / §4.12, fix #10708
BEZEL_TEST(builtin_generic_arity2_bound_element_substitution_10708,
           call_site_refuses_a_dictionary_of_int_at_an_ienumerable_int_bound) {
    auto r = runAot(R"(module Conf;
import System;
public class Helpers
  public static method Make<T>(): int where T: IEnumerable<int>
    return 0;
  end Make;
end Helpers;
public class Program
  public static method Main(): int
    var n := Helpers.Make<Dictionary<int, int>>();
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    expectRefused(r, "Dictionary<int, int>", ":10:14: ", 1);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
