// fix #10747 (§22.16 rules 1 and 4, v0.361): an INTERFACE member's `requires`
// clauses bind the implementing member, exactly as a base member's bind an
// override (#3611).
//
// Spec, verbatim (§22.16, v0.361): "Contracts are **slot-bound**: a clause
// declared on a virtual or abstract member, or on an interface member, is part
// of that slot's contract and binds every override and implementation. 1.
// **Clauses are inherited verbatim, never restated.** An override or
// implementing member does not repeat the base or interface clauses; its
// invocations are checked against them wherever the member is reached,
// directly or by dispatch." And rule 4: "A member reachable through several
// contract-bearing declarations has: effective `requires` = the **disjunction
// over roots** of each root's clause conjunction".
//
// Measured on the base r30-c1 @ 7c8facf6c: every program below ran the
// implementation unchecked (exit 1 / the unchecked result) instead of raising
// `ContractViolationException` (exit 99).
//
// Constant vs runtime argument: §22.16 *Discharge sites* makes a constant
// argument that folds a `requires` clause to `false` a compile error at the
// call; this compiler does not implement that fold for ANY `requires` call
// (an own clause on a direct call, or an inherited one through an override,
// raises at run time), so the interface-typed receiver follows the same
// convention and the constant-argument row below expects the run-time
// violation, as the same call through an override does.

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

namespace {

int runFull(const std::string& program) {
    auto r = bezel::test::runAot(program);
    return r.ran ? r.exitCode : -999;
}

}  // namespace

// The issue's own repro: a constant `-4` through an interface-typed receiver.
BEZEL_TEST(contract_interface_impl_inherit_requires_10747,
           constant_argument_through_interface_receiver_violates_spec_22_16) {
    BEZEL_EXPECT_EQ(runFull(
        "module M; "
        "public interface IHalf "
        "  method Half(x: int): int "
        "    requires(x > 0); "
        "end IHalf; "
        "public class C : IHalf "
        "  public method Half(x: int): int "
        "    return x / 2; "
        "  end Half; "
        "end C; "
        "public class App "
        "  public static method Main(): int "
        "    var c: IHalf := new C(); "
        "    try "
        "      var r: int := c.Half(-4); "
        "      Console.WriteLine(\"NO-VIOLATION\"); "
        "      return 1; "
        "    catch ContractViolationException => return 99; "
        "    end; "
        "  end Main; "
        "end App;"), 99);
}

// A run-time argument: the clause is checked in the implementation's prologue,
// wherever the member is reached.
BEZEL_TEST(contract_interface_impl_inherit_requires_10747,
           runtime_argument_through_interface_receiver_violates_spec_22_16) {
    BEZEL_EXPECT_EQ(runFull(
        "module M; "
        "public interface IHalf "
        "  method Half(x: int): int "
        "    requires(x > 0); "
        "end IHalf; "
        "public class C : IHalf "
        "  public method Half(x: int): int "
        "    return x / 2; "
        "  end Half; "
        "end C; "
        "public class App "
        "  public static method Main(): int "
        "    var c: IHalf := new C(); "
        "    var k := 0 - 4; "
        "    try "
        "      var r: int := c.Half(k); "
        "      return 1; "
        "    catch ContractViolationException => return 99; "
        "    end; "
        "  end Main; "
        "end App;"), 99);
}

// "directly or by dispatch": a call on the CLASS type reaches the same
// implementation, so it is checked too. The implementation also spells its
// parameter differently (§11.2 matches types, not names): the clause's `x`
// is the interface member's first parameter, so it must read `y`.
BEZEL_TEST(contract_interface_impl_inherit_requires_10747,
           direct_call_on_class_type_with_renamed_parameter_violates_spec_22_16) {
    BEZEL_EXPECT_EQ(runFull(
        "module M; "
        "public interface IHalf "
        "  method Half(x: int): int "
        "    requires(x > 0); "
        "end IHalf; "
        "public class C : IHalf "
        "  public method Half(y: int): int "
        "    return y / 2; "
        "  end Half; "
        "end C; "
        "public class App "
        "  public static method Main(): int "
        "    var c := new C(); "
        "    var k := 0 - 4; "
        "    try "
        "      var r: int := c.Half(k); "
        "      return 1; "
        "    catch ContractViolationException => return 99; "
        "    end; "
        "  end Main; "
        "end App;"), 99);
}

// An implementation INHERITED from a base class that does not itself list the
// interface: the derived class's conformance picks `Base.Half` as the witness.
BEZEL_TEST(contract_interface_impl_inherit_requires_10747,
           implementation_inherited_from_base_class_violates_spec_22_16) {
    BEZEL_EXPECT_EQ(runFull(
        "module M; "
        "public interface IHalf "
        "  method Half(x: int): int "
        "    requires(x > 0); "
        "end IHalf; "
        "public class Base "
        "  public method Half(x: int): int "
        "    return x / 2; "
        "  end Half; "
        "end Base; "
        "public class D : Base, IHalf "
        "end D; "
        "public class App "
        "  public static method Main(): int "
        "    var c: IHalf := new D(); "
        "    var k := 0 - 4; "
        "    try "
        "      var r: int := c.Half(k); "
        "      return 1; "
        "    catch ContractViolationException => return 99; "
        "    end; "
        "  end Main; "
        "end App;"), 99);
}

// A GENERIC interface: the clause is read under the implementation's own
// parameter, typed `string?` here.
BEZEL_TEST(contract_interface_impl_inherit_requires_10747,
           generic_interface_member_requires_violates_spec_22_16) {
    BEZEL_EXPECT_EQ(runFull(
        "module M; "
        "public interface IBox<T> "
        "  method Put(x: T): int "
        "    requires(x <> null); "
        "end IBox; "
        "public class Bx : IBox<string?> "
        "  public method Put(x: string?): int "
        "    return 1; "
        "  end Put; "
        "end Bx; "
        "public class App "
        "  public static method Main(): int "
        "    var b: IBox<string?> := new Bx(); "
        "    try "
        "      var r: int := b.Put(null); "
        "      return 1; "
        "    catch ContractViolationException => return 99; "
        "    end; "
        "  end Main; "
        "end App;"), 99);
}

// A member reached through an interface that INHERITS the clause-bearing one.
BEZEL_TEST(contract_interface_impl_inherit_requires_10747,
           member_reached_through_derived_interface_violates_spec_22_16) {
    BEZEL_EXPECT_EQ(runFull(
        "module M; "
        "public interface IHalf "
        "  method Half(x: int): int "
        "    requires(x > 0); "
        "end IHalf; "
        "public interface IChild : IHalf "
        "end IChild; "
        "public class C : IChild "
        "  public method Half(y: int): int "
        "    return y / 2; "
        "  end Half; "
        "end C; "
        "public class App "
        "  public static method Main(): int "
        "    var c: IChild := new C(); "
        "    var k := 0 - 4; "
        "    try "
        "      var r: int := c.Half(k); "
        "      return 1; "
        "    catch ContractViolationException => return 99; "
        "    end; "
        "  end Main; "
        "end App;"), 99);
}

// Rule 4: several contract roots combine as a DISJUNCTION. `Take(0)` satisfies
// neither `x > 0` (IPos) nor `v < 0` (INeg), so it is a violation; 5 and -5
// each satisfy one root and so are admitted through either static type
// (those admitting calls are corpus cases, not gtest rows: green on the base).
BEZEL_TEST(contract_interface_impl_inherit_requires_10747,
           two_roots_neither_satisfied_violates_spec_22_16_rule_4) {
    BEZEL_EXPECT_EQ(runFull(
        "module M; "
        "public interface IPos "
        "  method Take(x: int): int "
        "    requires(x > 0); "
        "end IPos; "
        "public interface INeg "
        "  method Take(v: int): int "
        "    requires(v < 0); "
        "end INeg; "
        "public class C : IPos, INeg "
        "  public method Take(n: int): int "
        "    return n; "
        "  end Take; "
        "end C; "
        "public class App "
        "  public static method Main(): int "
        "    var p: IPos := new C(); "
        "    var z := 0; "
        "    try "
        "      var r: int := p.Take(z); "
        "      return 1; "
        "    catch ContractViolationException => return 99; "
        "    end; "
        "  end Main; "
        "end App;"), 99);
}
