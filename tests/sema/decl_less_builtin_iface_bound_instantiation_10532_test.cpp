// Regression for #10532: a DECLARATION-LESS built-in interface bound is
// checked by HEAD NAME only, so `record R: IEnumerable<char>` is admitted at
// `where T: IEnumerable<int>` (§14.2, §14.1, stdlib §4.12, v0.361).
//
// THE RULE
// ========
// spec §14.2 (v0.361) *Interface conformance* (docs/Bezel_Language_Spec.md):
//
//   "2. **T is a record** that lists I (or any interface extending I) in its
//    inheritance clause and declares matching members"
//
// and *Type-parameter bounds*:
//
//   "`where T: IFoo` admits exactly the substitutions for which T conforms to
//    `IFoo` per the rule above."
//
// The rule reads what the candidate LISTS — and `record R: IEnumerable<char>`
// lists `IEnumerable<char>`, NOT `IEnumerable<int>`. spec §14.1 (*Instantiation
// and its site*) makes the reading exact:
//
//   "An instantiation of a generic declaration is the constructed type ...
//    obtained by SUBSTITUTING type arguments for its type parameters"
//
// THE DEFECT
// ==========
// `IEnumerable<T>` (and the rest of the declaration-less built-in interface
// family) carries NO synthesized declaration, so the §14.2 walk has no
// interface list to read and the compiler's own tables answer the question —
// and every table that does so for this family compared the HEAD only:
// `sema::declaresBuiltinInterface` (src/sema/SymbolCollection.cpp) matches
// `TypeSymbol::nonSymbolBaseRefs` by `headName()`, with no type-argument
// check, and the shared §14.2 predicate
// (`candidateConformsToDeclLessBuiltinIface`,
// src/sema/TypeResolution_Checks.cpp) read that answer.
//
// MEASURED on the base r30-c1 (351a06fdb), with the issue's own repro:
//
//   `Repo<R>` where `record R: IEnumerable<char>`, at `where T: IEnumerable<int>`
//       ACCEPTED (no diagnostic) — WRONG
//   `Repo<R>` where `record R: IEnumerable<int>`, at `where T: IEnumerable<char>`
//       ACCEPTED (no diagnostic) — WRONG
//
// THE FIX
// =======
// The shared §14.2 predicate compares the candidate's LISTED instantiation with
// the bound's own (§14.2 rules 1-4 and 7 read the inheritance clause AT THE
// INSTANTIATION), and an interface EXTENDING the bound's head contributes the
// instantiation its extension edge carries — `IList<int>` extends
// `IEnumerable<int>` (stdlib §4.1 / §4.12) and NOT `IEnumerable<char>`, and
// `IGrouping<TKey, T>` extends `IEnumerable<T>` (stdlib §5), so THAT edge
// passes its SECOND argument up.
//
// THE ROWS
// ========
// Four REJECT rows, each RED on the base (the program compiled with NO
// diagnostic) and GREEN with the fix (the §14.2 diagnostic fires at the
// instantiation site). The ADMITTING TWINS — a record that lists
// `IEnumerable<int>` (stdlib §4.12) AND DECLARES the interface's matching
// member, at `where T: IEnumerable<int>`, a class that lists `IList<int>`
// (stdlib §4.1) at `where T: IEnumerable<int>`, a `string` (stdlib §9.6) at
// `IEnumerable<char>` and an `Array<int>` (stdlib §4.4) at `IEnumerable<int>`
// (stdlib §4.12) — are GREEN on the base, so they are NOT gtest rows (lane
// contract §7): they are harvested into the conformance corpus from this
// lane's probe directory (`corpus-candidates/`).
//
// **⇒ THE RECORD TWIN NEEDS ITS MEMBER DECLARED.** A record that lists
// `IEnumerable<int>` and declares NONE of that interface's members is REFUSED
// by the MEMBER half of this composed rule — the #10533 commit on this stack
// (spec §14.2 rule 2: "T is a record that lists I (or any interface extending
// I) in its inheritance clause AND DECLARES MATCHING MEMBERS"). The rows here
// are the INSTANTIATION half, which does not change that: the record twin is
// admitted only WITH its member declared, and the seeded corpus artifact
// (`s14_2_m169a.bzl`) declares `GetEnumerator`, so it stays admitted.
//
// Every row's program LOOPS 200 times and prints on each turn, so the
// "the program did not run" assertion is an observation and not a tautology:
// a wrongly-admitted program would print 200 lines.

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

// The §14.2 refusal: the diagnostic fires at the instantiation site, the
// program never runs, and it prints nothing at all.
void expectRefused(const JitResult& r, const std::string& constraint) {
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "does not satisfy the constraint `" + constraint + "`"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "");
}

}  // namespace

// ============================================================================
// #10532's REPRO A — the issue's own program, verbatim: a record that lists
// `IEnumerable<char>` at `where T: IEnumerable<int>`.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix (the §14.2 diagnostic fires at the instantiation site).
// ============================================================================

// per §14.2 rule 2 and §14.1 *Instantiation and its site* (v0.361), fix #10532
BEZEL_TEST(decl_less_builtin_iface_bound_instantiation_10532,
           record_listing_ienumerable_char_is_refused_at_ienumerable_int_bound_14_2) {
    auto r = runAot(R"(
module M;
public record R: IEnumerable<char>
end R;
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<R>?;
end Use;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
  end Main;
end Program;
)");
    expectRefused(r, "where T: IEnumerable<int>");
}

// ============================================================================
// #10532's REPRO B — the same program the other way round: a record that
// lists `IEnumerable<int>` at `where T: IEnumerable<char>`.
//
// The bound's own instantiation is read at the same place, so the answer does
// not depend on which side spells the type argument.
// ============================================================================

// per §14.2 rule 2 and §14.1 *Instantiation and its site* (v0.361), fix #10532
BEZEL_TEST(decl_less_builtin_iface_bound_instantiation_10532,
           record_listing_ienumerable_int_is_refused_at_ienumerable_char_bound_14_2) {
    auto r = runAot(R"(
module M;
public record R: IEnumerable<int>
end R;
public class Repo<T> where T: IEnumerable<char>
end Repo;
public class Use
  private _r: Repo<R>?;
end Use;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
  end Main;
end Program;
)");
    expectRefused(r, "where T: IEnumerable<char>");
}

// ============================================================================
// The EXTENDING case: a class that lists `IList<int>` — `IList<T>` extends
// `IReadOnlyList<T>` and `ICollection<T>`, which extend
// `IReadOnlyCollection<T>`, which extends `IEnumerable<T>` (stdlib §4.1 and
// §4.12) — is admitted at `where T: IEnumerable<int>` and REFUSED at
// `where T: IEnumerable<char>`: the element type rides the extension edge.
// ============================================================================

// per §14.2 rule 1 and stdlib §4.1 / §4.12 (v0.361), fix #10532
BEZEL_TEST(decl_less_builtin_iface_bound_instantiation_10532,
           class_listing_ilist_int_is_refused_at_ienumerable_char_bound_14_2) {
    auto r = runAot(R"(
module M;
public class MyList: IList<int>
  private _a: Array<int>;
  public constructor()
    _a := [1, 2, 3];
  end constructor;
  public pure property Count: int => _a.Count;
  public property IsReadOnly: bool => false;
  public property [i: int]: int
    get => _a[i];
    set => _a[i] := value;
  end;
  public method Add(item: int)
  end Add;
  public method Clear()
  end Clear;
  public method Contains(item: int): bool
    return true;
  end Contains;
  public method Remove(item: int): bool
    return false;
  end Remove;
  public method Insert(index: int, item: int)
  end Insert;
  public method GetEnumerator(): owned IEnumerator<int>
    return _a.GetEnumerator();
  end GetEnumerator;
end MyList;
public class Repo<T> where T: IEnumerable<char>
end Repo;
public class Use
  private _r: Repo<MyList>?;
end Use;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
  end Main;
end Program;
)");
    expectRefused(r, "where T: IEnumerable<char>");
}

// ============================================================================
// The GROUPING case: `IGrouping<TKey, T>` extends `IEnumerable<T>` (stdlib
// §5) — so THAT edge passes its SECOND argument up, and a user interface
// extending `IGrouping<int, string>` conforms at `where T: IEnumerable<string>`
// and to no other instantiation.
// ============================================================================

// per §14.2 rule 3 and stdlib §5 (v0.361), fix #10532
BEZEL_TEST(decl_less_builtin_iface_bound_instantiation_10532,
           interface_extending_igrouping_is_refused_at_ienumerable_int_bound_14_2) {
    auto r = runAot(R"(
module M;
public interface IThing: IGrouping<int, string>
end IThing;
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<IThing>?;
end Use;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
  end Main;
end Program;
)");
    expectRefused(r, "where T: IEnumerable<int>");
}
