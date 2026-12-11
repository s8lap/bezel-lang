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
