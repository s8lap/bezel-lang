// Regression for the fix-forward of #10467 / #10466: a candidate that LISTS a
// built-in interface EXTENDING the bound's head conforms to that bound
// (§14.2, stdlib §4.1 / §4.2 / §4.12 / §5 / §2.10, v0.361).
//
// THE RULE
// ========
// spec §14.2 (v0.361) *Interface conformance* (docs/Bezel_Language_Spec.md):
//
//   "1. **T is a class** that lists I (or any interface extending I) in its
//    inheritance clause and declares matching members"
//   "2. **T is a record** that lists I (or any interface extending I) in its
//    inheritance clause and declares matching members"
//   "3. **T is an interface** that extends I ..."
//
// and *Type-parameter bounds*:
//
//   "`where T: IFoo` admits exactly the substitutions for which T conforms to
//    `IFoo` per the rule above."
//
// The "(or any interface extending I)" half is the STANDARD LIBRARY's own
// built-in interface hierarchy:
//
//   IReadOnlyCollection<T> : IEnumerable<T>                (stdlib §4.1)
//   IReadOnlyList<T>       : IReadOnlyCollection<T>        (stdlib §4.1)
//   ICollection<T>         : IReadOnlyCollection<T>        (stdlib §4.1)
//   IList<T>               : IReadOnlyList<T>, ICollection<T>   (stdlib §4.1)
//   IOwningCollection<T>   : IReadOnlyCollection<T>, IDisposable  (stdlib §4.2)
//   IOwningList<T>         : IReadOnlyList<T>, IOwningCollection<T>  (stdlib §4.2)
//   IGrouping<TKey, T>     : IEnumerable<T>                (stdlib §5)
//   IOrderedEnumerable<T>  : IEnumerable<T>                (stdlib §5)
//   IEnumerator<T>         : IDisposable                   (stdlib §4.12)
//   IAsyncDisposable       : IDisposable                   (stdlib §2.10)
//
// THE DEFECT
// ==========
// The shared §14.2 predicate `candidateConformsToDeclLessBuiltinIface`
// (sema/TypeBoundConformance.hpp; defined in src/sema/TypeResolution_Checks.cpp)
// compared the candidate's LISTED built-in interface heads with the bound's head
// BY NAME EQUALITY and never walked the built-in hierarchy — so a class that
// lists `IList<int>` was REFUSED at `where T: IEnumerable<int>`, a record that
// lists `IList<int>` at `where T: IReadOnlyCollection<int>`, an interface that
// extends `IGrouping<int, int>` at `where T: IEnumerable<int>`, and an
// interface that extends `IEnumerator<int>` (or `IAsyncDisposable`) at
// `where T: IDisposable`.
//
// §14.2 admits every one of those shapes, and the BASE admits them too: the
// predicate's own comment said "or an interface extending it" while the code
// compared names only. So the branch tip REFUSED a valid program that the base
// compiled — the §14.2 diagnostic fired on a program the spec admits.
//
// THE FIX
// =======
// The candidate's listed built-in heads are CLOSED over the standard library's
// own extension edges before they are compared with the bound's head
// (`kBuiltinInterfaceExtensionEdges` and `builtinInterfaceExtends`,
// src/sema/TypeResolution_Checks.cpp). The `IDisposable` half of that closure
// is the disposal family's own chain table
// (`common::kBuiltinDisposalFamilyHeads`, src/common/BuiltinRegistry.cpp),
// READ rather than copied.
//
// The closure goes through the candidate's USER-base closure as well, so a
// class that extends a user interface that lists `IList<int>` conforms at
// `IEnumerable<int>` too (§14.2 rules 1-4 and 7 read the chain).
//
// THE ROWS
// ========
// Two rows, both ADMIT rows: each program is REFUSED on the branch tip before
// the hierarchy walk and admitted with the fix. Row 1 is the reviewer's REAL
// program — a user class that lists `IList<int>` with the full `IList<int>`
// member set, passed to `Helper.Total<MyList>(l)` at `where T: IEnumerable<int>`
// — which prints 42 (it catches a name-equality predicate). Row 2 is the
// disposal edge (`IAsyncDisposable` : `IDisposable`). The other four controls
// (rev-m54's `corpus-candidates/s14_2_r54a..d`) are corpus cases, not gtest
// rows (the owner's base-green cap, 2026-11-12).
//
// The twins that stay out of this file (lane contract §7): a candidate that
// lists NOTHING must still be REFUSED at every one of these bounds (§14.2 rule
// 2), and a RECORD must still be refused at the disposal family (§9.7). Those
// are the rows the two sibling files pin
// (tests/sema/decl_less_builtin_iface_bound_record_10467_test.cpp,
// tests/sema/decl_less_builtin_iface_bound_value_builtin_10466_test.cpp).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The program COMPILED and RAN: no diagnostic, the process ran, and it printed
// `expected`. A §14.2 refusal prints nothing and never runs.
void expectAdmitted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

}  // namespace

// ============================================================================
// The reviewer's control (e): an INTERFACE that extends `IAsyncDisposable`
// conforms to `IDisposable` — `IAsyncDisposable` extends `IDisposable`
// (stdlib §2.10), which is the disposal family's own chain table's edge.
// ============================================================================

// per §14.2 rule 3 (stdlib §2.10), fix #10467 fix-forward
BEZEL_TEST(decl_less_builtin_iface_bound_hierarchy_10467,
           interface_extending_iasyncdisposable_conforms_at_idisposable_bound_14_2) {
    auto r = runAot(R"(
module Conf;

public interface Src: IAsyncDisposable
end Src;
public class Repo<T> where T: IDisposable
end Repo;
public class Use
  private _r: Repo<Src>?;
end Use;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectAdmitted(r, "ok\n");
}

// ============================================================================
// The reviewer's REAL program: a user class that LISTS `IList<int>` — with the
// full `IList<int>` member set — handed to a generic method whose type
// parameter is bound by `where T: IEnumerable<int>`. The program prints 42.
//
// This is the shape the §14.2 diagnostic fired on at the branch tip: "type
// argument `MyList` does not satisfy the constraint `where T: IEnumerable`".
// ============================================================================

// per §14.2 rule 1 (stdlib §4.1), fix #10467 fix-forward
BEZEL_TEST(decl_less_builtin_iface_bound_hierarchy_10467,
           user_class_listing_ilist_is_accepted_at_ienumerable_bound_14_2) {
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
public class Helper
  public static method Total<T>(xs: T): int where T: IEnumerable<int>
    return 42;
  end Total;
end Helper;
public class Program
  public static method Main()
    using var l := new MyList();
    Console.WriteLine(Helper.Total<MyList>(l));
  end Main;
end Program;
)");
    expectAdmitted(r, "42\n");
}
