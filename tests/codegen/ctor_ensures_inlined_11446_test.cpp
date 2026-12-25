// fix #11446 (§22.16, v0.377): the `ensures` clauses of a CONSTRUCTOR are
// evaluated at the constructor body's COMPLETION.
//
// Spec §22.16 "Evaluation semantics":
//   * "Member entry | bind arguments (§22.5's order) → `requires` clauses,
//     declaration order, stop at first `false` → `old` operands, textual
//     order → *constructors:* `base(...)`/`this(...)` chain → field
//     initializers (§22.8) → body"
//   * "Normal return edge | compute and bind the return value; every `out`
//     callee-local slot holds its final value → `ensures` clauses,
//     declaration order → the class invariant, at instrumented boundaries →
//     scope-end disposals and auto-drops (§37.5) → `out` copy-out and
//     return"
//   * "`ensures` clauses evaluate on every normal-completion path — a
//     `return`, a unit-typed method falling off its end, an arrow body's
//     completion, a constructor body's completion — and never on a path that
//     exits by `throw`"
//   * "`ensures` and `invariant` run under checked-contracts mode — a
//     per-build choice between two conformance modes … in unchecked (release)
//     mode — the default — unproven `ensures` and `invariant` clauses are not
//     evaluated … `requires` clauses are outside the mode entirely."
//
// The defect: a constructor body that is INLINED at the construction site has
// no epilogue of its own, so its `ensures` clauses were never evaluated.
// A RECORD's constructor body is inlined at the `new` site (`buildRecordValue`
// — a record is a by-value struct with no cross-module call to hook a check
// onto).
//
// A compiled constructor was already right: `emitConstructorBody` arms the
// method path's epilogue (`armEnsuresEpilogue`) and populates it
// (`finalizeEnsuresEpilogue`), so a violated postcondition raised
// ContractViolationException there. A GENERIC CLASS's constructor is compiled
// too (one constructor per generic instantiation, §14.1), so it takes that
// path as well. The inline site now evaluates the same clauses through the
// same helper (`emitEnsuresClauseChecks`), at the same point — the
// constructor body's completion.
//
// Each row drives the real AOT path in CHECKED-CONTRACTS mode
// (`runAotCheckedContracts` — the `opts.checkedContracts` bit, the same
// `--checked-contracts` the CLI flag sets). The programs discriminate with
// their exit code: 99 when the ContractViolationException was caught, 0 when
// the construction completed normally.
//
// The ORDER row: the record's field initializer sets the field to 10 and the
// constructor body sets it to 0, so the clause `ensures(Lo > 5)` is TRUE
// before the body and FALSE at the constructor's completion. A compiler that
// evaluated the clause at the wrong point would let the construction through.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

namespace {

// Checked-contracts mode (§22.16): the `ensures` clauses evaluate at the
// §22.16 points. The program's exit code is the discriminator: 99 = the
// ContractViolationException was raised and caught, 0 = the construction
// completed.
int runChecked(const std::string& program) {
    auto r = bezel::test::runAotCheckedContracts(program);
    return r.ran ? r.exitCode : -999;
}

// Two modules (an imported record) in checked-contracts mode.
int runCheckedModules(const std::vector<bezel::test::ModuleSource>& modules,
                      const std::string& entry) {
    bezel::codegen::CodegenOptions opts;
    opts.checkedContracts = true;
    auto r = bezel::test::runAotModules(modules, entry, opts);
    return r.ran ? r.exitCode : -999;
}

}  // namespace

// =========================================================================
// §22.16: a RECORD constructor's `ensures` clause is evaluated at the
// constructor body's completion. The record's construction is inlined at the
// `new` site (a record is a by-value struct), so before this fix the clause
// was never evaluated and the violated postcondition passed silently.
// The field initializer (10) vs the body (0) pins the evaluation POINT: the
// clause is false at the completion and true before the body.
// =========================================================================
BEZEL_TEST(ctor_ensures_inlined_11446,
           record_ctor_ensures_evaluated_at_completion_spec_22_16) {
    BEZEL_EXPECT_EQ(runChecked(
        "module M; import System; "
        "public record R "
        "  public Lo: int := 10; "
        "  public constructor(lo: int) "
        "    ensures(Lo > 5) "
        "    Lo := lo; "
        "  end constructor; "
        "end R; "
        "public class Program "
        "  public static method Main(): int "
        "    var r: int := 0; "
        "    try "
        "      var v := new R(0); "
        "    catch "
        "      var ex: ContractViolationException => r := 99; "
        "    end; "
        "    return r; "
        "  end Main; "
        "end Program;"), 99);
}

// =========================================================================
// §22.16: a GENERIC RECORD constructor's `ensures` clause is evaluated at
// the constructor body's completion (the record path, with the record's own
// type argument substituted).
// =========================================================================
BEZEL_TEST(ctor_ensures_inlined_11446,
           generic_record_ctor_ensures_evaluated_at_completion_spec_22_16) {
    BEZEL_EXPECT_EQ(runChecked(
        "module M; import System; "
        "public record Box<T> "
        "  public Lo: int := 10; "
        "  public constructor(lo: int) "
        "    ensures(Lo > 5) "
        "    Lo := lo; "
        "  end constructor; "
        "end Box; "
        "public class Program "
        "  public static method Main(): int "
        "    var r: int := 0; "
        "    try "
        "      var v := new Box<int>(0); "
        "    catch "
        "      var ex: ContractViolationException => r := 99; "
        "    end; "
        "    return r; "
        "  end Main; "
        "end Program;"), 99);
}

// =========================================================================
// §22.16: an IMPORTED record's constructor — reconstructed at the importer
// and inlined at the importer's `new` site — evaluates its `ensures` clause
// at the constructor body's completion too (§2.5 / §9.2).
// =========================================================================
BEZEL_TEST(ctor_ensures_inlined_11446,
           imported_record_ctor_ensures_evaluated_at_completion_spec_22_16) {
    const std::vector<bezel::test::ModuleSource> modules = {
        {"L",
         "module L; import System; "
         "public record R "
         "  public Lo: int := 10; "
         "  public constructor(lo: int) "
         "    ensures(Lo > 5) "
         "    Lo := lo; "
         "  end constructor; "
         "end R;"},
        {"M",
         "module M; import System; import L; "
         "public class Program "
         "  public static method Main(): int "
         "    var r: int := 0; "
         "    try "
         "      var v := new L.R(0); "
         "    catch "
         "      var ex: ContractViolationException => r := 99; "
         "    end; "
         "    return r; "
         "  end Main; "
         "end Program;"}};
    BEZEL_EXPECT_EQ(runCheckedModules(modules, "M"), 99);
}
