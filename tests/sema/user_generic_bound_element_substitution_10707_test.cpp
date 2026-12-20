// fix #10707 (spec §14.2 *Interface conformance* rule 1, §14.1
// *Instantiation and its site*, stdlib §4.1 / §4.12, v0.361): a USER
// GENERIC class's ELEMENT TYPE was not substituted into its OWN declared
// conformance, so `MyList<int>` — a generic class that declares `IList<T>` —
// was REFUSED at `where T: IEnumerable<int>`.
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
// So the candidate `MyList<int>` — the instantiation of `class MyList<T>` —
// LISTS `IList<int>`, and `IList<T>` extends `IReadOnlyList<T>` and
// `ICollection<T>`, which extend `IReadOnlyCollection<T>`, which extends
// `IEnumerable<T>` (stdlib §4.1, §4.12). The instantiation `MyList<int>`
// therefore reaches `IEnumerable<int>` and NO other instantiation of that
// head: the ELEMENT TYPE rides the extension edge. `IEnumerable<int>` is the
// instantiation the bound names, so the candidate CONFORMS.
//
// THE DEFECT
// ==========
// The §14.2 walk read the candidate's DECLARED base refs — the declaration's
// own `IList<T>`, carrying the type PARAMETER — and compared them with the
// bound's `IEnumerable<int>`, so `T` was compared with `int` and the
// candidate was REFUSED. The BUILT-IN generic's half of the same defect was
// fixed by #10696 (`Array<string>` at `where T: IEnumerable<int>`); the USER
// GENERIC path still read the declaration's unsubstituted base refs.
//
// MEASURED on the base (r30-c1, 534231a4a), with the issue's own repro:
//
//   `Repo<MyList<int>>` at `where T: IEnumerable<int>`
//       REFUSED — "type argument `MyList<int>` does not satisfy the constraint
//       `where T: IEnumerable<int>` (§14.2)" — WRONG
//   `Repo<MyList<string>>` at `where T: IEnumerable<int>`
//       REFUSED — RIGHT (the element type still rides the edge)
//   `Repo<MyList>` — the NON-GENERIC twin, `class MyList: IList<int>`
//       ADMITTED — RIGHT (the corpus pins it: s14_2_9710)
//
// THE FIX reads the DECLARED base refs AT THE INSTANTIATION — the compiler's
// own substitution walker (`sema::substituteGenericArgs`, sema/SubstArgs.hpp)
// over the level's declared parameter names bound to that level's type
// arguments (§14.1) — and reads the candidate's DECLARED MEMBER types at the
// same instantiation (§11.2's member match is "under the interface's
// substitution"; the candidate's side is under the CANDIDATE's).
//
// THE ROWS
// ========
// Three ADMISSION rows, each RED on the base (the program is REFUSED at the
// instantiation site, so it never runs) and GREEN with the fix (it compiles,
// RUNS, and prints).
//
//   Row 1 — the issue's own repro, at the TYPE-NAMING site: a nullable field
//           of type `Repo<MyList<int>>`, plus a 200x loop that instantiates
//           the generic — with the ASan leg (`runAotChecked`), so the leak
//           check has teeth.
//   Row 2 — the same conformance reached THROUGH A USER INTERFACE
//           (`class MyList<T>: IMyList<T>` where `interface IMyList<T>:
//           IList<T>`): each level of the user-base closure is read at ITS OWN
//           instantiation, so the candidate's listing reaches `IList<int>`
//           through `IMyList<int>`.
//   Row 3 — the type-argument CALL site, the same bound read through a
//           generic method's own `where` clause (§14.1 requires the naming
//           site and the call site to agree).
//
// The ADMITTING TWINS and the MUST-STILL-REFUSE rows are left in this lane's
// probe directory under `corpus-candidates/` for the harvest lane: they are
// decided by the spec sentence, so they are corpus cases and not gtest rows
// (lane contract §7).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The concatenated text of every diagnostic — the ASan / LSan report reaches
// the harness inside a diagnostic message.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// fix #10792 (§22.15 rule 1 "Checking and dispatch", stdlib §4.1, v0.363):
// the three `Count` members below are declared `pure` because the head they
// implement says so — stdlib §4.1 declares `IReadOnlyCollection<T>.Count` as
// `pure readonly property Count: int;`, and §22.15 rule 1 ("a class member
// implementing a pure interface member must be declared `pure`; omission is a
// compile error at the … implementation") makes the pure-ness an OBLIGATION
// the conforming class discharges. The body is pure either way (`Array<T>.Count`
// is pure-declared, stdlib §4.4). NOTHING else about these rows changed: the
// programs, the assertions and the expectations are the #10707 rows' own.
//
// ============================================================================
// Row 1 — the issue's own repro: `MyList<int>` (a USER GENERIC class that
// declares `IList<T>`) at `where T: IEnumerable<int>`.
//
// The program is the issue's repro VERBATIM (`class MyList<T>: IList<T>` with
// the §4 collection family's members, `class Repo<T> where T: IEnumerable<int>`
// and `class Use` with the nullable `Repo<MyList<int>>` field), plus a 200x
// loop that instantiates the generic so the leak check has teeth.
//
// RED on the base (the program is REFUSED at the instantiation site — the
// §14.2 diagnostic fires and the program never runs) and GREEN with the fix.
//
// The ASan leg (`runAotChecked`) instruments the GENERATED code, so the leak
// check is the compiler's own memory net and not a tautology.
// ============================================================================

// per §14.2 rule 1 and §14.1 *Instantiation and its site* (v0.361), stdlib
// §4.1 / §4.12, fix #10707
BEZEL_TEST(user_generic_bound_element_substitution_10707,
           naming_site_admits_a_user_generic_class_listing_ilist_at_an_ienumerable_int_bound) {
    auto r = runAotChecked(R"(module Conf;
import System;
public class MyList<T>: IList<T>
  private _a: Array<T>;
  public constructor() _a := []; end constructor;
  public pure property Count: int => _a.Count;
  public property IsReadOnly: bool => false;
  public property [i: int]: T
    get => _a[i];
    set => _a[i] := value;
  end;
  public method Add(item: T)
  end Add;
  public method Clear()
  end Clear;
  public method Contains(item: T): bool => true;
  public method Remove(item: T): bool => false;
  public method Insert(index: int, item: T)
  end Insert;
  public method GetEnumerator(): owned IEnumerator<T> => _a.GetEnumerator();
end MyList;
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<MyList<int>>?;
end Use;
public class Program
  public static method Main(): int
    var i: int := 0;
    while i < 200 do
      using var r: Repo<MyList<int>> := new Repo<MyList<int>>();
      Console.WriteLine("ok");
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 rounds, each printing "ok".
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "ok\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    assertNoLeak(r);
}

// ============================================================================
// Row 2 — the same conformance reached THROUGH A USER INTERFACE: the
// candidate lists `IMyList<T>` (a user interface) and that interface lists
// `IList<T>`.
//
// §14.2 rules 1-4 and 7 read the candidate's own inheritance clause AND the
// chain of USER interfaces it extends, and each level of that chain is read at
// ITS OWN instantiation (§14.1): `MyList<int>` lists `IMyList<int>`, whose own
// declared base `IList<T>` is read at `IMyList`'s arguments — `IList<int>`.
//
// RED on the base (the program is REFUSED at the instantiation site) and GREEN
// with the fix.
// ============================================================================

// per §14.2 rule 1 and §14.1 *Instantiation and its site* (v0.361), stdlib
// §4.1 / §4.12, fix #10707
BEZEL_TEST(user_generic_bound_element_substitution_10707,
           naming_site_admits_a_user_generic_class_listing_a_user_interface_at_an_ienumerable_int_bound) {
    auto r = runAot(R"(module Conf;
import System;
public interface IMyList<T>: IList<T>
end IMyList;
public class MyList<T>: IMyList<T>
  private _a: Array<T>;
  public constructor() _a := []; end constructor;
  public pure property Count: int => _a.Count;
  public property IsReadOnly: bool => false;
  public property [i: int]: T
    get => _a[i];
    set => _a[i] := value;
  end;
  public method Add(item: T)
  end Add;
  public method Clear()
  end Clear;
  public method Contains(item: T): bool => true;
  public method Remove(item: T): bool => false;
  public method Insert(index: int, item: T)
  end Insert;
  public method GetEnumerator(): owned IEnumerator<T> => _a.GetEnumerator();
end MyList;
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<MyList<int>>?;
end Use;
public class Program
  public static method Main(): int
    var i: int := 0;
    while i < 200 do
      using var r: Repo<MyList<int>> := new Repo<MyList<int>>();
      Console.WriteLine("ok");
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 rounds, each printing "ok".
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "ok\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

// ============================================================================
// Row 3 — the type-argument CALL site: the same bound read through a generic
// method's own `where` clause.
//
// §14.1 (*Instantiation and its site*) requires the rule to fire "at every
// such site": the type NAMING site and the type-argument CALL site must read
// ONE answer, so a candidate the naming site admits is admitted at the call
// site too (and a candidate it refuses is refused there).
//
// RED on the base (the program is REFUSED at the call site) and GREEN with
// the fix.
// ============================================================================

// per §14.2 rule 1 and §14.1 *Instantiation and its site* (v0.361), stdlib
// §4.1 / §4.12, fix #10707
BEZEL_TEST(user_generic_bound_element_substitution_10707,
           call_site_admits_a_user_generic_class_listing_ilist_at_an_ienumerable_int_bound) {
    auto r = runAot(R"(module Conf;
import System;
public class MyList<T>: IList<T>
  private _a: Array<T>;
  public constructor() _a := []; end constructor;
  public pure property Count: int => _a.Count;
  public property IsReadOnly: bool => false;
  public property [i: int]: T
    get => _a[i];
    set => _a[i] := value;
  end;
  public method Add(item: T)
  end Add;
  public method Clear()
  end Clear;
  public method Contains(item: T): bool => true;
  public method Remove(item: T): bool => false;
  public method Insert(index: int, item: T)
  end Insert;
  public method GetEnumerator(): owned IEnumerator<T> => _a.GetEnumerator();
end MyList;
public class Helpers
  public static method Make<T>(): int where T: IEnumerable<int>
    return 0;
  end Make;
end Helpers;
public class Program
  public static method Main(): int
    var n := Helpers.Make<MyList<int>>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ok\n");
}
