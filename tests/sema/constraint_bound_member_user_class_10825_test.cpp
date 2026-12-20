// Sema/Codegen — fix #10825 (§14.2 / §11.2 / §12.1, v0.363) + stdlib §4.12.
//
// THE DEFECT. A `where` bound naming a BUILTIN COLLECTION interface puts that
// interface's members on the type parameter's surface (§14.2, v0.340: "Inside
// the generic body, T's surface includes IFoo's members"), and the sema side
// admits the member — the standard library's own surface table
// (sema/BuiltinIfaceMembers.hpp) says the head declares it. But when the
// SUBSTITUTION is a USER CLASS, the codegen refused the call:
//
//     "`GetEnumerator` through a type parameter has no dispatch for the
//      substituted receiver type `MyList`: the compiler can enumerate a
//      CONCRETE array-backed collection through a constrained type parameter
//      (stdlib §4.12 / §4.1); the collection-interface heads erase the
//      concrete backing"
//
// The refusal was right for a BUILT-IN collection head and wrong for a user
// class: the collection dispatch is STRUCTURAL (it serves the built-in
// array-backed collections), but a user class carries the member ITSELF, and
// §11.2 / §12.1 make the conforming class's own declaration the witness —
// "Implementation may be direct (the class declares the matching members)".
// So `T.GetEnumerator()` under `where T: IEnumerable<int>`, substituted by a
// user class, has to reach the class's own `GetEnumerator` — exactly as the
// direct spelling `myList.GetEnumerator()` reaches it.
//
// THE FIX. The codegen resolves the member on the CONCRETE class's own
// declaration (the class's members, by the class's declaration — no name
// list), and dispatches it there. The receiver's static type is restated to
// the concrete class for the duration of that call's lowering, and restored
// afterwards: the AST and its sema types are shared by every specialization
// of a generic body (§2.8.3 rule 4 — one body, one substitution at a time).
//
// THE VALUES. Every accepted row asserts the program's EXACT stdout, so a
// member that was admitted but not lowered (a degraded slot) fails the row.
// The enumeration rows read the ELEMENTS the substituted class enumerates,
// and the `Add` row reads the user's OWN side effect — a zero-valued
// degradation cannot pass either.
//
// ORACLE. `runAot`. The rows assert the exact stdout and the exit code, so a
// compile-time reject, a crash, or a degraded slot cannot pass.
//
// THE LEAK. The rows whose class holds an `Array<int>` field LEAK that array
// (184 bytes in 2 allocations) — a PRE-EXISTING defect of a user class that
// holds an array, measured on the base with a class that has no generic in it
// at all (see the handback). `runAot` runs with the leak detector OFF (the
// #1822 sweep's `detect_leaks=0`), so these rows measure the DISPATCH and
// not that other defect.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// Assert the program COMPILES, runs to completion, and prints exactly `out`.
void expectStdout(const std::string& prog, const std::string& out) {
    JitResult r = runAot(prog);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// ROW 1 — stdlib §4.12: `IEnumerable<T>` declares
// `method GetEnumerator(): owned IEnumerator<T>`. The bound's member is
// reachable on a USER-CLASS substitution, and the enumerator really iterates
// the substituted class's elements — 10 and 20, summed to 30.
//
// The shape is the issue's repro (the R47 review rev-m102c's `q40`/`q41`):
// a user class implementing the builtin enumeration head, a generic
// `Repo<T> where T: IEnumerable<int>` holding it in a `T`-typed field, and
// `_t.GetEnumerator()` in the generic body. The review's probe had an EMPTY
// `Add` body (so its value was 0); this row's `Add` really stores, so the
// expected value is 30 and a degraded (zero-valued) enumerator cannot pass.
//
// RED on the base: the base REFUSES the program ("`GetEnumerator` through a
// type parameter has no dispatch for the substituted receiver type `MyList`").
BEZEL_TEST(constraint_bound_member_user_class_10825,
           bound_getenumerator_on_a_user_class_substitution_runs_spec_4_12) {
    expectStdout(
        "module M10825; "
        "import System; "
        "public class MyList: IEnumerable<int> "
        "private _a: Array<int>; "
        "public constructor() _a := []; end constructor; "
        "public method Add(item: int) _a.Add(item); end Add; "
        "public method GetEnumerator(): owned IEnumerator<int> "
        "=> _a.GetEnumerator(); "
        "end MyList; "
        "public class Repo<T> where T: IEnumerable<int> "
        "private _t: T; "
        "public constructor(t: T) _t := t; end constructor; "
        "public method Sum(): int "
        "var n: int := 0; "
        "using var e := _t.GetEnumerator(); "
        "while e.MoveNext() do n := n + e.Current; end; "
        "return n; "
        "end Sum; "
        "end Repo; "
        "public class Program "
        "public static method Main(): int "
        "using var l: MyList := new MyList(); "
        "l.Add(10); "
        "l.Add(20); "
        "using var r: Repo<MyList> := new Repo<MyList>(l); "
        "Console.WriteLine(r.Sum()); "
        "return 0; "
        "end Main; "
        "end Program;",
        "30\n");
}

// ROW 2 — the OTHER builtin head the issue names (stdlib §4.1's `IList<T>`,
// whose `GetEnumerator` it inherits through `IReadOnlyList<T>` →
// `IReadOnlyCollection<T>` → `IEnumerable<T>`): the class declares the whole
// `IList<int>` surface, so the bound's member reaches the class's own
// declaration the same way.
//
// The value is the class's OWN first element — 7 — so a degraded enumerator
// (a zero-valued slot) cannot pass.
BEZEL_TEST(constraint_bound_member_user_class_10825,
           bound_getenumerator_on_an_ilist_user_class_substitution_runs_spec_4_1) {
    expectStdout(
        "module M10825; "
        "import System; "
        "public class MyList: IList<int> "
        "private _a: Array<int>; "
        "public constructor() _a := []; end constructor; "
        "public pure property Count: int => _a.Count; "
        "public property IsReadOnly: bool => false; "
        "public property [i: int]: int "
        "get => _a[i]; "
        "set => _a[i] := value; "
        "end; "
        "public method Add(item: int) _a.Add(item); end Add; "
        "public method Clear() end Clear; "
        "public method Contains(item: int): bool => true; "
        "public method Remove(item: int): bool => false; "
        "public method Insert(index: int, item: int) end Insert; "
        "public method GetEnumerator(): owned IEnumerator<int> "
        "=> _a.GetEnumerator(); "
        "end MyList; "
        "public class Repo<T> where T: IList<int> "
        "private _t: T; "
        "public constructor(t: T) _t := t; end constructor; "
        "public method First(): int "
        "using var e := _t.GetEnumerator(); "
        "if e.MoveNext() then return e.Current; end if; "
        "return 0; "
        "end First; "
        "end Repo; "
        "public class Program "
        "public static method Main(): int "
        "using var l: MyList := new MyList(); "
        "l.Add(7); "
        "using var r: Repo<MyList> := new Repo<MyList>(l); "
        "Console.WriteLine(r.First()); "
        "return 0; "
        "end Main; "
        "end Program;",
        "7\n");
}

// ROW 3 — a NON-enumeration member of the bound, on a user-class
// substitution: stdlib §4.1's `ICollection<T>` declares
// `method Add(item: T)`, and the substituted class's OWN `Add` runs — its
// side effect is the row's evidence (a degraded call would drop it, and the
// program's own answer would change).
//
// This is the shape the #7086 family pinned as a REFUSAL
// (`constraint_collection_member_7086`'s
// `user_class_substitution_is_rejected_spec_4_1`); §14.2 says the member IS
// on the parameter's surface and §11.2 / §12.1 say the class's own
// declaration is the witness, so the refusal was the defect. The row that
// pinned it is updated by this commit.
//
// This row's class holds no array, so it leaks nothing.
BEZEL_TEST(constraint_bound_member_user_class_10825,
           bound_add_on_a_user_class_substitution_calls_the_class_spec_4_1) {
    expectStdout(
        "module M10825; "
        "import System; "
        "public class MyList: ICollection<int> "
        "private _n: int; "
        "public pure property Count: int => _n; "
        "public property IsReadOnly: bool => false; "
        "public method Add(item: int) Console.WriteLine(\"added\"); end Add; "
        "public method Clear() end Clear; "
        "public method Contains(item: int): bool => false; "
        "public method Remove(item: int): bool => false; "
        "public method GetEnumerator(): owned IEnumerator<int> "
        "=> new Array<int>(0).GetEnumerator(); "
        "end MyList; "
        "public class Repo<T> where T: ICollection<int> "
        "private _t: T; "
        "public constructor(t: T) _t := t; end constructor; "
        "public method AddSeven(): int "
        "_t.Add(7); "
        "return 1; "
        "end AddSeven; "
        "end Repo; "
        "public class Program "
        "public static method Main(): int "
        "using var l: MyList := new MyList(); "
        "using var r: Repo<MyList> := new Repo<MyList>(l); "
        "Console.WriteLine(r.AddSeven()); "
        "return 0; "
        "end Main; "
        "end Program;",
        "added\n1\n");
}

// ROW 4 — the substitution's member is VIRTUAL, and the value that reaches
// the call is a SUBCLASS instance: the dispatch must stay DYNAMIC, so the
// OVERRIDE runs.
//
// §12.1: a `virtual` member is dispatched through the vtable slot, so the
// receiver's RUNTIME type picks the body. The type parameter's substitution
// names the STATIC type (`Base`), while the value stored in the `T`-typed
// field is a `Derived` — so a fix that turned the call into a DIRECT call to
// `Base.Add` would print "base" and be silently wrong. The row pins the
// dynamic answer ("derived").
//
// This row's classes hold no array, so it leaks nothing.
BEZEL_TEST(constraint_bound_member_user_class_10825,
           bound_member_on_a_user_class_substitution_stays_dynamic_spec_12_1) {
    expectStdout(
        "module M10825; "
        "import System; "
        "public class Base: ICollection<int> "
        "private _n: int; "
        "public constructor() _n := 0; end constructor; "
        "public pure property Count: int => _n; "
        "public property IsReadOnly: bool => false; "
        "public virtual method Add(item: int) Console.WriteLine(\"base\"); "
        "end Add; "
        "public method Clear() end Clear; "
        "public method Contains(item: int): bool => false; "
        "public method Remove(item: int): bool => false; "
        "public method GetEnumerator(): owned IEnumerator<int> "
        "=> new Array<int>(0).GetEnumerator(); "
        "end Base; "
        "public class Derived: Base "
        "public constructor() end constructor; "
        "public override method Add(item: int) Console.WriteLine(\"derived\"); "
        "end Add; "
        "end Derived; "
        "public class Repo<T> where T: ICollection<int> "
        "private _t: T; "
        "public constructor(t: T) _t := t; end constructor; "
        "public method AddSeven(): int "
        "_t.Add(7); "
        "return 1; "
        "end AddSeven; "
        "end Repo; "
        "public class Program "
        "public static method Main(): int "
        "using var d: Derived := new Derived(); "
        "using var r: Repo<Base> := new Repo<Base>(d); "
        "Console.WriteLine(r.AddSeven()); "
        "return 0; "
        "end Main; "
        "end Program;",
        "derived\n1\n");
}
