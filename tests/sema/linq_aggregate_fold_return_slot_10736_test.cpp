// fix #10736 (stdlib §5 / §27.3 / §14.5 phase 2 / §5.1, v0.361): the stdlib
// §5 `Aggregate` fold's RETURN slot is not type-checked, so a fold whose
// result type is not the accumulator type is admitted and the accumulator is
// silently type-confused.
//
// THE RULE. stdlib §5 declares
// `public method Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum;`
// — the fold's return slot is `TAccum`, a CLOSED slot (bound by the seed and
// by the accumulator parameter). §14.5 phase 2: "the lambda's inferred return
// type then unifies against the function type's return position, binding type
// parameters still free. When the substituted return position contains no
// free type parameter, the lambda's inferred return type must equal it or
// implicitly convert to it (§5.1)". §27.3: "at a call argument the same check
// applies to the slot after §14.5's substitution — the body is typed, and its
// inferred return type must equal the target's return slot or implicitly
// convert to it".
//
// THE DEFECT. The §5 operators carry NO MethodDecl and NO MethodSymbol (the
// compiler provides them), so §22.5's `checkArgsAgainstParams` never ran for
// them and their DECLARED formals were never read. The ONE shared path —
// `ExprTC::checkLinqCallbackFormal` — judged the RETURN slot for the two slots
// stdlib §5 FIXES (`Predicate`'s `bool` and `SelectMany`'s `IEnumerable<U>`)
// and NOT for the `Fold` slot: the `Fold` arm built the formal as
// `(accTy, T) -> accTy` and the house check SKIPS the return slot for a FRESH
// LAMBDA (`skipShapeCheck` — "a fresh lambda's param/return SHAPES stay
// target-typed"), so nothing compared the lambda's inferred return type with
// `TAccum`.
//
// MEASURED on this branch's base (issue #10736's repro, verbatim):
//
//   var x := a.Aggregate(0, lambda(acc: int, i: int) => "s");
//
// compiled with NO diagnostic (rc=0) and the program printed GARBAGE
// (`2465952` — the `string`'s bytes read out of the `int` accumulator slot)
// and exited 0.
//
// THE ROWS. The issue's own repro (the written-accumulator spelling) and the
// UN-WRITTEN-accumulator spelling of the same defect (there the accumulator
// takes the seed's type, so the fold's return slot is `int` all the same).
//
// THE ADMITTING TWINS — the legal folds stdlib §5 declares (the `int`
// accumulator, the `string` accumulator, the CLASS accumulator, the
// un-annotated accumulator) — are base-green controls, so they are NOT gtest
// rows: they are left for the conformance corpus under
// `<scratch>/probes/corpus-candidates/`, with the deciding sentences.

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

// §27.3's return-slot rule as the §5 callback check reports it — the house
// sentence for a callback whose return type does not agree with the
// operator's declared return slot, with the stdlib §5 parameter name and the
// operator's own name.
std::string foldReturnSlotNeedle(const char* returnType, const char* slotType) {
    return std::string("the argument `fold` to call to `Aggregate` has a "
                       "return type `") +
           returnType +
           "` that does not agree with the target function type's return slot `" +
           slotType + "`";
}

}  // namespace

// ---------------------------------------------------------------------------
// REJECT 1/2 — THE ISSUE'S OWN REPRO, verbatim: on the base it compiled
// clean and the program printed garbage.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_aggregate_fold_return_slot_10736,
           aggregate_int_accumulator_string_result_rejected_spec_27_3) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [1, 2, 3];
    var x := a.Aggregate(0, lambda(acc: int, i: int) => "s");
    Console.WriteLine(x.ToString());
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, foldReturnSlotNeedle("string", "int"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 2/2 — the UN-WRITTEN accumulator spelling: §27.4 takes the
// accumulator's type from the SEED (the `seed: TAccum` slot binds TAccum),
// so the fold's return slot is `int` all the same. On the base this compiled
// clean too.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_aggregate_fold_return_slot_10736,
           aggregate_unwritten_accumulator_string_result_rejected_spec_27_3) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [1, 2, 3];
    var x := a.Aggregate(0, lambda(acc, i: int) => "s");
    Console.WriteLine(x.ToString());
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, foldReturnSlotNeedle("string", "int"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
