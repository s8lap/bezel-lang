// fix #10635 (stdlib §5 / §14.5 phase 1 + *Agreement*, v0.362): the stdlib
// §5 `Aggregate` fold's ACCUMULATOR type and the SEED's type could disagree,
// and the fold then ran at the SEED's width — the accumulator slot held the
// fold's result at the seed's type, so a `long` / `double` fold was truncated
// into an `int` slot.
//
// THE RULE. stdlib §5 declares
// `public method Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum;`
// — TAccum is a TYPE PARAMETER of the operator. §14.5 phase 1 binds it from
// the seed AND from the fold's accumulator parameter: "Each argument whose
// type is self-determined — every non-function-typed argument, a function-typed
// *value*, and a lambda's **annotated** parameter types — is unified
// structurally against its parameter type". §14.5's *Agreement* then decides
// the pair: "All bindings a type parameter receives — across arguments, lambda
// returns, and the target — must be the **same type**. Two different bindings
// are an inference failure: a compile error naming the type parameter and both
// types, remedied with explicit type arguments or an explicit cast", and
// "Nullability is therefore part of a binding, and *Agreement* below polices
// it: an `X` bound `int` at one position and `int?` at another is an
// inference failure, not a widening". The compiler "computes no common
// supertype and no widened join — `Util.Pick<T>(a: T, b: T)` called as
// `Pick(1, 2L)` or as `Pick(dog, animal)` is an error, not `long` or
// `Animal`".
//
// So the SEED's type and the fold's WRITTEN accumulator type must be the SAME
// type; where they are not, the call is a compile error. The REMEDY is
// §14.5's own: cast the seed to the accumulator's type (`long(0)`), or write
// the type argument explicitly.
//
// THE DEFECT. The §5 operators carry NO MethodDecl and NO MethodSymbol (the
// compiler provides them), so §14.5's inference never ran for them: the
// `Fold` arm of `ExprTC::checkLinqCallbackFormal` judged the seed at the
// `seed: TAccum` slot by §5.1 CONVERSION only, so a seed that CONVERTS to the
// written accumulator (`int` → `long`, `string` → `string?`) was admitted.
// The backend then took the accumulator's LLVM type from the SEED's VALUE
// (LlvmBackend_Calls.cpp's `.Aggregate` arm), so the fold's `long` result was
// stored into the seed's 32-bit slot.
//
// MEASURED on this branch's base (r30-c1 @ e1a7a4e7d), the issue's own repro
// verbatim:
//
//   var a: Array<int> := [3, 1, 2];
//   var r := a.Aggregate(0, lambda(acc: long, x: int) => acc + 5000000000L);
//
// compiled with NO diagnostic (rc=0) and the program printed `2115098112` —
// the 64-bit sum truncated into the seed's `int` slot (the expected value is
// `15000000000`). The `double` fold of the same repro printed an unrelated
// large integer.
//
// The USER twin rejects the same programs, and always has — the house's own
// §14.5 implementation reports them: `Fold3<T, A>(f: (A, T) -> A, seed: A,
// xs: Array<T>)` called with a written `long` accumulator and an `int` seed
// reports "inconsistent type-argument inference: type parameter `A` cannot be
// bound to both `long` and a different type — all arguments for a type
// parameter must agree (§14.1, #896)".
//
// THE ROWS. The issue's own repro (the `long` accumulator), the `double`
// accumulator of the same repro, the same rejection over a `List` receiver and
// over a user iterator, and the fold that WRITES its accumulator parameter.
// Each is RED on the base: the program compiled clean there and printed a
// truncated or garbage value.
//
// NOT A ROW — THE NULLABLE AXIS. A `string` seed at a written `string?`
// accumulator is the SAME §14.5 disagreement in its nullable form ("Nullability
// is therefore part of a binding"), and the codegen suite
// `aggregate_string_accumulator_discharge_6395` pins five LEAK rows on it —
// so it is not rejected here (the written parameter type is judged at the
// substituted slot under §27.3's rule and §27.1.1's parameter bullet, which
// relates a `string` slot by the nullable view). It is a base-green control
// and goes to the corpus with the deciding sentence.
//
// THE ADMITTING TWINS — the legal folds stdlib §5 declares (the `int`, the
// `long`, the `double` and the `string` accumulator, the un-annotated
// accumulator, and the §14.5 remedy — the same program with the seed cast) —
// are base-green controls, so they are NOT gtest rows: they are left for the
// conformance corpus under `<scratch>/probes/corpus-candidates/`, with the
// deciding sentences.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

const bezel::Diagnostic* findDiag(const JitResult& r,
                                   const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return &d;
    return nullptr;
}

// §14.5's *Agreement* as the §5 operator's own binding reports it — the
// house's conflicting-inference wording, naming BOTH types, with the
// operator's own type parameter.
std::string agreementNeedle(const char* seedType, const char* accumType) {
    return std::string("inconsistent type-argument inference: type parameter "
                       "`TAccum` cannot be bound to both `") +
           seedType + "` and `" + accumType +
           "` — all arguments for a type parameter must agree (§14.5)";
}

// The common shape: an `Array<int>` source and one `Aggregate` call whose
// accumulator type is the one under test.
std::string aggregateProgram(const std::string& fold) {
    return std::string("module M;\n"
                       "public class Program\n"
                       "  public static method Main(): int\n"
                       "    var a: Array<int> := [3, 1, 2];\n"
                       "    var r := a.Aggregate(0, ") +
           fold +
           ");\n"
           "    Console.WriteLine($\"{r}\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ---------------------------------------------------------------------------
// REJECT 1/5 — THE ISSUE'S OWN REPRO, verbatim: on the base it compiled clean
// and the program printed `2115098112` instead of `15000000000`.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_aggregate_accumulator_agreement_10635,
           aggregate_int_seed_long_accumulator_rejected_spec_14_5) {
    auto r = runAot(aggregateProgram(
        "lambda(acc: long, x: int) => acc + 5000000000L"));
    const auto* d = findDiag(r, agreementNeedle("int", "long"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 2/5 — the `double` accumulator of the same repro: on the base the
// program printed an unrelated large integer (the `double` result read out of
// the `int` slot).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_aggregate_accumulator_agreement_10635,
           aggregate_int_seed_double_accumulator_rejected_spec_14_5) {
    auto r = runAot(aggregateProgram("lambda(acc: double, x: int) => acc + x"));
    const auto* d = findDiag(r, agreementNeedle("int", "double"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 3/5 — the same shape over a `LinkedList` receiver (stdlib §4's
// `LinkedList<T>`): the §5 operators are receiver-independent, so the
// rejection must be too.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_aggregate_accumulator_agreement_10635,
           aggregate_over_a_linked_list_receiver_int_seed_long_accumulator_rejected_spec_14_5) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: LinkedList<int> := [3, 1, 2];
    var r := a.Aggregate(0, lambda(acc: long, x: int) => acc + 5000000000L);
    Console.WriteLine($"{r}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, agreementNeedle("int", "long"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 4/5 — the same shape over a USER iterator source (`IEnumerable<int>`),
// the third receiver stdlib §5's operators run over.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_aggregate_accumulator_agreement_10635,
           aggregate_over_an_iterator_source_int_seed_long_accumulator_rejected_spec_14_5) {
    auto r = runAot(R"(module M;
public class Src: IEnumerable<int>
  private _i: int := 0;
  public method GetEnumerator(): IEnumerator<int>
    return new En();
  end GetEnumerator;
end Src;
public class En: IEnumerator<int>
  private _i: int := 0;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: int => _i;
end En;
public class Program
  public static method Main(): int
    var a := new Src();
    var r := a.Aggregate(0, lambda(acc: long, x: int) => acc + 5000000000L);
    Console.WriteLine($"{r}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, agreementNeedle("int", "long"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 5/5 — THE FOLD THAT WRITES ITS ACCUMULATOR: a block-bodied fold
// that ASSIGNS to the accumulator parameter. The written accumulator type is
// still the fold's own declaration of TAccum, so the disagreement with the
// `int` seed is §14.5's inference failure whatever the body does.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_aggregate_accumulator_agreement_10635,
           aggregate_fold_writing_its_accumulator_rejected_spec_14_5) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var r := a.Aggregate(0, lambda(acc: long, x: int) => do
      acc := acc + x;
      return acc;
    end);
    Console.WriteLine($"{r}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, agreementNeedle("int", "long"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
