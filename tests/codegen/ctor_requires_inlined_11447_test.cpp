// fix #11447 (§22.16 / §9.2, v0.377): a constructor's `requires` clauses are
// evaluated at the member's ENTRY — and a constructor body that is INLINED at
// the construction site had no prologue of its own, so the clause was never
// evaluated at all.
//
// Spec §22.16 "Evaluation semantics":
//   * "Member entry | bind arguments (§22.5's order) → `requires` clauses,
//     declaration order, stop at first `false` → `old` operands, textual
//     order → *constructors:* `base(...)`/`this(...)` chain → field
//     initializers (§22.8) → body"
//   * "`requires` clauses evaluate before any of the member's own execution —
//     before a constructor's `base(...)`/`this(...)` chain, before field
//     initializers, before the first body statement — in declaration order,
//     stopping at the first clause producing `false`, which faults with
//     `ContractViolationException` raised from the member (parameters bound;
//     no body effect has occurred; the object and all arguments are exactly
//     as the caller left them, clauses being pure)."
//   * "**`requires` violations are always-on**: an unproven `requires` clause
//     is compiled as a runtime check in every build mode; it is never elided."
//   * "A clause expression may fault (an indexer's
//     `IndexOutOfRangeException`, …). The fault propagates from the clause's
//     evaluation point as itself — never converted to
//     `ContractViolationException`, because the clause did not evaluate to
//     `false`; it failed to evaluate, which is a bug in the contract, and the
//     original exception is its diagnosis."
//
// The defect: a record's constructor body is INLINED at the `new` site (a
// record is a by-value struct with no cross-module call to hook a check
// onto), so it had no `requires` prologue: a violated precondition passed
// silently — a record value that violates its own precondition existed.
//
// A COMPILED constructor was already right: `emitConstructorBody` calls
// `emitRequiresPrologue` at the compiled constructor's entry. The inline
// site now evaluates its clauses through that SAME function, at the same
// point — after the arguments are bound, before the `base(...)`/`this(...)`
// chain, before the field initializers and before the first body statement.
//
// Every row below drives the real AOT path in the DEFAULT build mode (plain
// `runAot` / `runAotModules`): `requires` is always-on, so the mode switch
// `--checked-contracts` (which governs `ensures` and `invariant` only,
// §22.16 "Failure semantics") must NOT change the outcome. The programs
// discriminate with their exit code: 99 when the ContractViolationException
// was caught, 7 when a DIFFERENT exception was caught (a clause that faulted),
// 100 when the clause fired BEFORE the field initializer ran, 0 when the
// construction completed normally.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

namespace {

// The default build mode: `requires` is always-on (§22.16), so the plain
// oracle is the strict one for these rows.
int run(const std::string& program) {
    auto r = bezel::test::runAot(program);
    return r.ran ? r.exitCode : -999;
}

// Two modules (an imported record) in the default build mode.
int runModules(const std::vector<bezel::test::ModuleSource>& modules,
               const std::string& entry) {
    auto r = bezel::test::runAotModules(modules, entry);
    return r.ran ? r.exitCode : -999;
}

}  // namespace

// =========================================================================
// §22.16: a RECORD constructor's `requires` clause is evaluated at the
// member's entry. The record's construction is INLINED at the `new` site,
// so before this fix the clause was never evaluated and the violated
// precondition passed silently ("made 0", exit 0 — issue #11447's repro).
// =========================================================================
BEZEL_TEST(ctor_requires_inlined_11447,
           record_ctor_requires_evaluated_at_entry_spec_22_16) {
    BEZEL_EXPECT_EQ(run(
        "module M; import System; "
        "public record R "
        "  public readonly property Lo: int; "
        "  public constructor(lo: int) "
        "    requires(lo > 0) "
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
// §22.16: the clause evaluates BEFORE the record's field initializers —
// "before field initializers, before the first body statement". The record's
// field initializer calls a static counter, so a compiler that evaluated the
// clause after the field initializers would leave the counter at 1; the
// row's exit code (100) asserts BOTH the violation (the CVE was caught) and
// the ORDER (the counter is still 0).
// =========================================================================
BEZEL_TEST(ctor_requires_inlined_11447,
           record_ctor_requires_precedes_field_initializers_spec_22_16) {
    BEZEL_EXPECT_EQ(run(
        "module M; import System; "
        "public class Counter "
        "  public static N: int := 0; "
        "  public static method Bump(): int "
        "    N := N + 1; "
        "    return N; "
        "  end Bump; "
        "end Counter; "
        "public record R "
        "  public Lo: int := Counter.Bump(); "
        "  public constructor(lo: int) "
        "    requires(lo > 0) "
        "    Lo := lo; "
        "  end constructor; "
        "end R; "
        "public class Program "
        "  public static method Main(): int "
        "    var r: int := 0; "
        "    try "
        "      var v := new R(0); "
        "    catch "
        "      var ex: ContractViolationException => r := 100; "
        "    end; "
        "    return r + Counter.N; "
        "  end Main; "
        "end Program;"), 100);
}

// =========================================================================
// §22.16: a GENERIC RECORD constructor's `requires` clause is evaluated at
// the member's entry (the record path, with the record's own type argument
// substituted).
// =========================================================================
BEZEL_TEST(ctor_requires_inlined_11447,
           generic_record_ctor_requires_evaluated_at_entry_spec_22_16) {
    BEZEL_EXPECT_EQ(run(
        "module M; import System; "
        "public record Box<T> "
        "  public readonly property Lo: int; "
        "  public constructor(lo: int) "
        "    requires(lo > 0) "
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
// and inlined at the importer's `new` site — evaluates its `requires` clause
// at the member's entry too (§2.5 / §9.2).
// =========================================================================
BEZEL_TEST(ctor_requires_inlined_11447,
           imported_record_ctor_requires_evaluated_at_entry_spec_22_16) {
    const std::vector<bezel::test::ModuleSource> modules = {
        {"L",
         "module L; import System; "
         "public record R "
         "  public readonly property Lo: int; "
         "  public constructor(lo: int) "
         "    requires(lo > 0) "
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
    BEZEL_EXPECT_EQ(runModules(modules, "M"), 99);
}

// =========================================================================
// §22.16: a `this(...)`-chaining constructor's OWN `requires` clauses
// evaluate at the chaining constructor's member entry — before the chain.
// Before this fix the chaining constructor's clause was never evaluated (the
// chain target's own clause was: it is a compiled constructor, whose
// prologue `emitConstructorBody` emits).
// =========================================================================
BEZEL_TEST(ctor_requires_inlined_11447,
           record_this_chain_ctor_requires_evaluated_at_entry_spec_22_16) {
    BEZEL_EXPECT_EQ(run(
        "module M; import System; "
        "public class Gate "
        "  public static Ok: bool := false; "
        "end Gate; "
        "public record R "
        "  public readonly property N: int; "
        "  public constructor(n: int) "
        "    requires(n > 0) "
        "    N := n; "
        "  end constructor; "
        "  public constructor() "
        "    requires(Gate.Ok) "
        "    this(42); "
        "  end constructor; "
        "end R; "
        "public class Program "
        "  public static method Main(): int "
        "    var r: int := 0; "
        "    try "
        "      var v := new R(); "
        "    catch "
        "      var ex: ContractViolationException => r := 99; "
        "    end; "
        "    return r; "
        "  end Main; "
        "end Program;"), 99);
}

// =========================================================================
// §22.16: a clause that FAULTS (rather than evaluating to false) propagates
// as ITSELF — "never converted to `ContractViolationException`, because the
// clause did not evaluate to `false`". The row's exit code (7, the
// `Exception` arm) says the fault was the indexer's own
// IndexOutOfRangeException, not a ContractViolationException (99).
// =========================================================================
BEZEL_TEST(ctor_requires_inlined_11447,
           record_ctor_requires_clause_fault_propagates_spec_22_16) {
    BEZEL_EXPECT_EQ(run(
        "module M; import System; import System.Collections.Generic; "
        "public record R "
        "  public readonly property N: int; "
        "  public constructor(xs: Array<int>) "
        "    requires(xs[5] > 0) "
        "    N := 1; "
        "  end constructor; "
        "end R; "
        "public class Program "
        "  public static method Main(): int "
        "    using var xs: Array<int> := [1]; "
        "    try "
        "      var v := new R(xs); "
        "    catch "
        "      var ex: ContractViolationException => return 99;, "
        "      var ex2: Exception => return 7; "
        "    end; "
        "    return 0; "
        "  end Main; "
        "end Program;"), 7);
}
