// fix #10572 (stdlib §5 / §27.1.1 / §27.3, v0.361): the stdlib §5 LINQ
// operator's FUNCTION-TYPED argument — the callback — is the operator's
// DECLARED formal, and the callback's WRITTEN parameter type is judged as a
// value's parameter slot under §27.1.1.
//
// THE DEFECT. The §5 operators carry NO MethodDecl and NO MethodSymbol (the
// compiler provides them), so §22.5's `checkArgsAgainstParams` never ran for
// them and their declared formals were never read: a callback whose written
// parameter type CONTRADICTED the source element type compiled clean, and was
// then called through the one-argument trampoline with the WRONG types.
//
// MEASURED on this branch's base (issue #10572's repro, verbatim):
// `Array<int>.Select(lambda(x: string) => x)` compiled with NO diagnostic
// (rc=0) and the program died with SEGV (rc=139) — the closure read the
// `int` element as a `string`. The USER-call twin REJECTS the same lambda:
//
//   Take(f: (int, int) -> int)   // called with lambda(x: string, y: string) => 0
//   -> the argument `f` to call to `Take` is a lambda whose parameter 1 type
//      annotation does not agree with the target function type's parameter slot
//
// THE RULE. §27.1.1's last paragraph: "the admission of a **lambda literal**
// at a target-typed non-call position … is the one other site-typed bridge —
// the literal, like a formed reference, is typed at the site: its body's
// inferred return type converts to the target's return slot under §5.1, while
// **a written parameter type or return ascription is judged as a value's slot
// under this subsection** (§27.3)". §27.3's *Admission at a target-typed
// non-call position*: "an explicitly written parameter type is judged as a
// value's parameter slot under §27.1.1: the target's parameter type must be
// identical to it or reach it as §27.1.1's parameter bullet states at a
// class, interface or `string` slot".
//
// THE ROWS. One per operator family — the twelve the issue measures, each in
// the issue's own spelling — and each pinned to the EXACT house sentence,
// with the stdlib §5 parameter name the diagnostic names (`predicate`,
// `selector`, `key`, `fold`, `combine` — stdlib §5's own declarations).
//
// Every row is RED on the base: the program compiled clean there (and the
// issue's repro SEGFAULTED), and it is GREEN with the fix — rejected at
// compile time, with a real source location and the house's own sentence.
//
// The ADMITTING TWINS — the callbacks the §5 formals admit (the un-annotated
// lambda, the correctly annotated lambda, the CONTRAVARIANT supertype
// annotation) — are base-green controls, so they are NOT gtest rows: they are
// left for the conformance corpus under
// `<scratch>/probes/corpus-candidates/`, with the deciding sentences. The one
// thing a corpus case cannot express — the ASan/LSan leg over a loop — is
// carried by the codegen suite's single boundary control
// (tests/codegen/linq_lambda_param_types_10572_test.cpp).

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot — AOT + native exec oracle
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotOut;  // the boundary controls' stdout channel

namespace {

const bezel::Diagnostic* findDiag(const bezel::test::JitResult& r,
                                  const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return &d;
    return nullptr;
}

// §27.1.1's parameter bullet as a call reports it — the house sentence for a
// lambda whose WRITTEN parameter type does not agree with the target
// function type's parameter slot, with the stdlib §5 parameter name and the
// operator's own name.
std::string lambdaParamNeedle(const char* param, const char* op,
                              int paramIndex) {
    return std::string("the argument `") + param + "` to call to `" + op +
           "` is a lambda whose parameter " + std::to_string(paramIndex) +
           " type annotation does not agree with the target function type's "
           "parameter slot";
}

}  // namespace

// ---------------------------------------------------------------------------
// REJECT 1/12 — `Select` (stdlib §5: `public method Select<U>(selector: (T)
// -> U): IEnumerable<U>;`). THE ISSUE'S OWN REPRO, verbatim: on the base it
// compiled clean and the program SEGFAULTED at runtime (the closure read the
// `int` element as a `string`).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           select_issue_repro_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.Select(lambda(x: string) => x);
    for var s in b do
      Console.WriteLine(s);
    end for;
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("selector", "Select", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 2/12 — `Where` (stdlib §5: `public method Where(predicate: (T) ->
// bool): IEnumerable<T>;`).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           where_predicate_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.Where(lambda(x: string) => true);
    Console.WriteLine($"{b.Count()}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("predicate", "Where", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 3/12 — `Any` (stdlib §5: `public method Any(predicate: (T) ->
// bool): bool;`).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           any_predicate_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    Console.WriteLine($"{a.Any(lambda(x: string) => true)}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("predicate", "Any", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 4/12 — `All` (stdlib §5: `public method All(predicate: (T) ->
// bool): bool;`).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           all_predicate_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    Console.WriteLine($"{a.All(lambda(x: string) => true)}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("predicate", "All", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 5/12 — `Aggregate` (stdlib §5: `public method Aggregate<TAccum>(seed:
// TAccum, fold: (TAccum, T) -> TAccum): TAccum;`). The fold is the TWO-slot
// formal, so the SECOND parameter slot is the one the element type fixes.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           aggregate_fold_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    Console.WriteLine($"{a.Aggregate(0, lambda(acc: int, x: string) => acc)}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("fold", "Aggregate", 2));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 6/12 — `SelectMany` (stdlib §5: `public method SelectMany<U>(selector:
// (T) -> IEnumerable<U>): IEnumerable<U>;`).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           select_many_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.SelectMany(lambda(x: string) => a);
    Console.WriteLine($"{b.Count()}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("selector", "SelectMany", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 7/12 — `OrderBy` (stdlib §5: `public method OrderBy<TKey>(key: (T) ->
// TKey): IOrderedEnumerable<T> where TKey: IComparable<TKey>;`).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           order_by_key_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.OrderBy(lambda(x: string) => x);
    Console.WriteLine($"{b.Count()}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("key", "OrderBy", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 8/12 — `Zip` (stdlib §5: `public method Zip<U, R>(other:
// IEnumerable<U>, combine: (T, U) -> R): IEnumerable<R>;`). The combiner is
// the TWO-slot formal `(T, U)`; the FIRST slot is the receiver's element.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           zip_combine_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.Zip(a, lambda(p: string, q: string) => 0);
    Console.WriteLine($"{b.Count()}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("combine", "Zip", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 9/12 — the PREDICATE overload of `First` (stdlib §5: `public method
// First(predicate: (T) -> bool): T;`).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           first_predicate_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    Console.WriteLine($"{a.First(lambda(x: string) => true)}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("predicate", "First", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 10/12 — `TakeWhile` (stdlib §5: `public method TakeWhile(predicate:
// (T) -> bool): IEnumerable<T>;`).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           take_while_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.TakeWhile(lambda(x: string) => true);
    Console.WriteLine($"{b.Count()}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("predicate", "TakeWhile", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 11/12 — the SELECTOR overload of `Max` (stdlib §5: `public method
// Max<U>(selector: (T) -> U): U where U: IComparable<U>;`).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           max_selector_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    Console.WriteLine($"{a.Max(lambda(x: string) => x)}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("selector", "Max", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 12/12 — `GroupBy` (stdlib §5: `public method GroupBy<TKey>(key: (T)
// -> TKey): IEnumerable<IGrouping<TKey, T>> where TKey: hashable;`).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           group_by_key_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.GroupBy(lambda(x: string) => x);
    Console.WriteLine($"{b.Count()}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("key", "GroupBy", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// THE `Aggregate` SEED SLOT — stdlib §5: `public method Aggregate<TAccum>(
// seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum;`.
//
// TAccum is a TYPE PARAMETER of the operator. The check judges a fold whose
// accumulator parameter is WRITTEN against that written type, and judges the
// seed at the `seed: TAccum` slot: a seed that does not CONVERT to the written
// accumulator is rejected (the two rows below). Neither row is an admission
// oracle for the converting shapes: §14.5's *Agreement* (v0.361) binds TAccum
// from the seed AND the annotated accumulator and requires the SAME type, so
// a `string` seed at a written `string?` accumulator and an `int` literal
// seed at a written `long` accumulator are inference failures by the spec.
// Both still compile (as on the base) — a pre-existing silent acceptance,
// tracked by #10635; the codegen suite
// `aggregate_string_accumulator_discharge_6395` pins the first shape's memory
// behaviour, not its admission.
//
// MEASURED on the campaign base (r30-c1): both programs below compiled clean
// and SEGFAULTED (rc=139) — the fold read the seed at the accumulator's
// written type. On the arm this fix-forward sits on (the formal built as
// `(seedTy, T) -> seedTy`) they were rejected with the PARAMETER-slot
// sentence instead, judging the written accumulator against the seed — the
// same formal that falsely rejected the six admitted #6395 folds.
// ===========================================================================

// ---------------------------------------------------------------------------
// REJECT — a `string` seed at a written `int` accumulator.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           aggregate_seed_not_convertible_to_written_accumulator_rejected_spec_5_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<string> := ["aa", "bb"];
    var r := a.Aggregate("x", lambda(acc: int, y: string) => acc + 1);
    Console.WriteLine($"{r}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(
        r, "the argument `seed` to call to `Aggregate` has a type that is not "
           "implicitly convertible to the target type (§5.1)");
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT — the NULLABLE axis in the narrowing direction: a `string?` seed at
// a written `string` accumulator (§5.1 has no `T?` -> `T` conversion; the
// admitted direction, `string` -> `string?`, is the #6395 suite's). The
// house check reports the nullable axis with its own §7 sentence.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           aggregate_nullable_seed_at_non_nullable_accumulator_rejected_spec_7) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<string> := ["aa", "bb"];
    var seed: string? := null;
    var r := a.Aggregate(seed, lambda(acc: string, y: string) => acc + y);
    Console.WriteLine($"{r}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(
        r, "the argument `seed` to call to `Aggregate` is nullable but the "
           "target type is non-nullable (§7)");
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// THE BOUNDARY CONTROLS (two, per the suite's budget) — the shapes the §5
// check must NOT judge, because the call does NOT reach the §5 operator.
//
// A §5 callback is judged against the §5 operator's DECLARED formal — but
// only when the call RESOLVED to the §5 operator. A USER method that merely
// shares an operator's name owns the call in two ways:
//
//   * §26.5 rule 1 (v0.361): "If `x`'s declared type (or any base type)
//     *declares* any instance member named `Foo` — of any arity,
//     applicability, or accessibility — instance resolution is committed and
//     extension blocks are **never consulted** for that name on that
//     receiver." So a class's own `Where` takes the call, and the callback is
//     judged against the USER's own formal — by the ordinary user-call path
//     (§22.5's `checkArgsAgainstParams`, §27.1.1 / §27.3);
//   * §26.5.1's ranking (v0.278): the APPLICABLE extension candidates are
//     ranked by the specificity of their declared heads, so a USER extension
//     declared over the ARRAY type is more specific than the stdlib's own
//     extension block for the enumerable head and takes the call.
//
// In BOTH cases the §5 operator's `(T) -> bool` formal is a formal the call
// NEVER reaches, so judging the callback against it draws a diagnostic that
// names a parameter the user's method does not have.
//
// MEASURED on the 19cc99a4f arm (the arm this fix-forward sits on): both
// programs were REJECTED with "the argument `predicate` to call to `Where` /
// `Any` is a lambda whose parameter 1 type annotation does not agree with the
// target function type's parameter slot" — the §5 parameter name and the §5
// formal, for a USER method that has neither.
//
// These two rows are the suite's boundary controls: they are GREEN on the
// campaign base (r30-c1 — the programs are valid there and have always been)
// and RED on the 19cc99a4f arm, so they pin the fix-forward's SCOPE: the §5
// check judges the §5 operator's callback and nothing else.
// ===========================================================================

// ---------------------------------------------------------------------------
// ADMIT 1/2 — a USER class's OWN instance member named like a §5 operator.
// §26.5 rule 1 commits the call to the class's own `Where(f: (string) ->
// bool): int`; the `lambda(s: string)` fits THAT formal, so the program runs
// and prints the user's own answer (1).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           user_instance_member_own_where_is_not_judged_spec_26_5_rule_1) {
    BEZEL_EXPECT_EQ(runAotOut(R"(module P;
public class Bag : IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): IEnumerator<int>
    yield return 1;
    yield return 2;
  end GetEnumerator;
  public method Where(f: (string) -> bool): int
    if f("x") then return 1; end if;
    return 0;
  end Where;
end Bag;
public class Program
  public static method Main(): int
    var b := new Bag();
    Console.WriteLine($"{b.Where(lambda(s: string) => s.Length > 0)}");
    return 0;
  end Main;
end Program;
)"),
                     "1");
}

// ---------------------------------------------------------------------------
// ADMIT 2/2 — a USER extension block on `Array<int>` declaring an operator
// name. §26.5.1's ranking makes the user's `extension Array<int>` block more
// specific than stdlib §5's `extension IEnumerable<T>` block, so the call is
// the USER's `Any(f: (string) -> bool): int`; the `lambda(s: string)` fits it
// and the program prints the user's own answer (7).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           user_extension_any_is_not_judged_spec_26_5_1) {
    BEZEL_EXPECT_EQ(runAotOut(R"(module P;
extension Array<int>
  public method Any(f: (string) -> bool): int
    if f("ab") then return 7; end if;
    return 0;
  end Any;
end;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1];
    Console.WriteLine($"{a.Any(lambda(s: string) => s.Length > 1)}");
    return 0;
  end Main;
end Program;
)"),
                     "7");
}

// ===========================================================================
// §27.1.1's CONTRAVARIANT PARAMETER RULE AT A CLASS / INTERFACE / `string`
// SLOT — the callbacks the §5 formals ADMIT although the written parameter
// type is not the element type.
//
// §27.1.1 (v0.361): "**Parameter slots** of class or interface type, nullable
// or not, are **contravariant**: the target's parameter type must reach the
// value's by a reference conversion (§5.1), its nullable lift or the nullable
// view of a reference type, never the view's reverse; a `string` slot relates
// by the nullable view alone — a `(Animal) -> ()` value is usable where
// `(Dog) -> ()` is expected, and a `(string?) -> ()` value where
// `(string) -> ()` is". §5.1 lists "any type to `Object`: reference types
// (classes including the heap arrays, interfaces, `string`, function types)
// directly" among the reference conversions.
//
// MEASURED (review rev-m103-ff2, Finding 1): the first three #10572 commits
// judged the callback with the house check alone, whose slot relation reads
// an `Object` written type and every GENERIC slot as invariant (#6724), and
// REJECTED every program below; each compiled and ran on the base. The three
// ADMIT rows are RED on that arm and GREEN with the local contravariant rule
// in `checkLinqCallbackFormal`. The `string?` row is GREEN on the arm once it
// sits on fix #10594 (the house check's `string` nullable-view relation) and
// pins that the §5 path keeps reaching it.
// ===========================================================================

// ---------------------------------------------------------------------------
// ADMIT — an `Object` annotation over an INTERFACE element and over a CLASS
// element (`Sh` -> `Object`, `Ci` -> `Object`: §5.1 reference conversions).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572_contravariant,
           object_annotation_over_class_and_interface_element_admitted_spec_27_1_1) {
    auto r = runAot(R"(module P;
public interface Sh
  method A(): int;
end Sh;
public class Ci : Sh
  public constructor() end constructor;
  public method A(): int return 4; end A;
end Ci;
public class Program
  public static method Main(): int
    var a: Array<Sh> := [new Ci(), new Ci()];
    Console.WriteLine($"{a.Any(lambda(s: Object) => true)}");
    var c: Array<Ci> := [new Ci()];
    Console.WriteLine($"{c.Any(lambda(s: Object?) => s <> null)}");
    var n := a.Where(lambda(s: Object) => true).Count();
    Console.WriteLine($"{n}");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\n2\n"));
}

// ---------------------------------------------------------------------------
// ADMIT — a `string?` annotation over a `string` element: "a `string` slot
// relates by the nullable view alone", in the widening direction.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572_contravariant,
           nullable_string_annotation_over_string_element_admitted_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var b: Array<string> := ["a", "bb"];
    Console.WriteLine($"{b.Where(lambda(s: string?) => s <> null).Count()}");
    Console.WriteLine($"{b.Any(lambda(s: string?) => s = null)}");
    using var e := b.Select(lambda(s: string?) => s ?? "z");
    Console.WriteLine($"{e.Count()}");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2\nFalse\n2\n"));
}

// ---------------------------------------------------------------------------
// ADMIT — a GENERIC class slot: an implemented interface (`Array<int>` ->
// `IEnumerable<int>`, a §5.1 reference conversion) and the nullable lift
// (`Array<int>` -> `Array<int>?`).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572_contravariant,
           generic_class_element_supertype_and_nullable_annotations_admitted_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<Array<int>> := [[1, 2], [3]];
    Console.WriteLine($"{a.Where(lambda(x: IEnumerable<int>) => true).Count()}");
    Console.WriteLine($"{a.Where(lambda(x: Array<int>?) => x <> null).Count()}");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2\n2\n"));
}

// ---------------------------------------------------------------------------
// REJECT — the rule's LIMITS (each a plausible over-wide version of the fix
// would admit it; each compiled on the base):
//   * a `string` slot relates by the nullable view ALONE, so `string` ->
//     `Object` is refused;
//   * never the view's REVERSE: a NULLABLE class element at a non-nullable
//     `Object` annotation is refused (the house check admits every source at
//     an `Object` target, so the local rule checks the nullability itself);
//   * a VALUE slot is invariant: `int` -> `Object` (a boxing conversion, not
//     a reference conversion) is refused.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572,
           string_element_object_annotation_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var b: Array<string> := ["a", "bb"];
    Console.WriteLine($"{b.Any(lambda(s: Object) => true)}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("predicate", "Any", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

BEZEL_TEST(linq_lambda_param_types_10572,
           nullable_class_element_nonnullable_object_annotation_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Ci
  public constructor() end constructor;
end Ci;
public class Program
  public static method Main(): int
    var c: Array<Ci?> := [new Ci(), null];
    Console.WriteLine($"{c.Any(lambda(s: Object) => true)}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("predicate", "Any", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

BEZEL_TEST(linq_lambda_param_types_10572,
           value_element_object_annotation_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [1, 2];
    Console.WriteLine($"{a.Any(lambda(x: Object) => true)}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, lambdaParamNeedle("predicate", "Any", 1));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
