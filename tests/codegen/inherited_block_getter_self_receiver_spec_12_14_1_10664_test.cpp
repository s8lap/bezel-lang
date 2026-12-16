// Regression tests for #10664: an INHERITED BLOCK-bodied `T` getter read
// through `this` / `base` / a bare name in a derived class whose type
// parameter is named differently (or not at all) calls the ERASED getter
// (`bz$prop$PD$get`, returning the §14.1 `i32` placeholder) against a witness
// that returns a `string` (a `ptr`), and the module fails IR verification.
//
// Spec §12 (v0.361): a derived class inherits its base's members.
// Spec §14.1: the base's `T` is bound by the argument the inheritance clause
// names — `DG<X>: B<X>` binds `B`'s `T` to `X`.
// Spec §23.3: "Each accessor uses `=> expression` or `=> do ... end`" — two
// spellings of ONE getter, so both must be lowered under the declaring
// class's instantiation.
//
// THE DEFECT. The block-getter read sites in `LlvmBackend_Exprs.cpp` (the
// qualified `this.PD` / `base.PD` read and the BARE `PD` read) installed no
// substitution for a SELF receiver: a self receiver carries no expression
// type, so the getter was instantiated under the READING class's
// substitution (`{X = string}`), in which the getter's own `T` is bound to
// nothing. The EXPRESSION-bodied twin had the same defect and was fixed by
// fix-forward #10459 (`ComputedGetterInlineScope` / `SelfReceiverSubst`);
// the block-bodied read sites take no such step.
//
// per §12, §14.1, §23.3, v0.361, #10664
//
// The ADMITTING TWINS of these rows — the same shapes with a legal value (a
// TYPED receiver, the same-name hierarchy `DG<T>: B<T>`, the property
// declared in the reading class itself, the EXPRESSION-bodied getter, a
// STATIC block-bodied property) — are green on the base and on this tip, so
// they are NOT gtest rows (a row that is green on the base pins nothing).
// They are left in the lane's probe directory under `corpus-candidates/` for
// the harvest lane.

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The program ran to completion: it compiled, the toolchain was NOT skipped
// (a skip must fail the row, not pass it silently), it exited normally with
// the program's own exit code, and it printed exactly the expected output.
void expectOutput(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The generic base with its BLOCK-bodied `T` getter, the derived class whose
// type parameter is named DIFFERENTLY (`X`, not `T`), and the read through
// `this`. `read` is the receiver spelling under test.
std::string program(const char* read) {
    std::string s;
    s += "module M;\n";
    s += "public class B<T>\n";
    s += "  protected _v: T;\n";
    s += "  public constructor(v: T) _v := v; end constructor;\n";
    s += "  public property PD: T\n";
    s += "    get => do\n";
    s += "      return _v;\n";
    s += "    end;\n";
    s += "  end PD;\n";
    s += "end B;\n";
    s += "public class DG<X>: B<X>\n";
    s += "  public constructor(v: X) base(v); end constructor;\n";
    s += "  public method I(): X => ";
    s += read;
    s += ";\n";
    s += "end DG;\n";
    s += "public class Program\n";
    s += "  public static method Main(): int\n";
    s += "    using var d := new DG<string>(\"abc\");\n";
    s += "    Console.WriteLine(d.I().Length);\n";
    s += "    return 0;\n";
    s += "  end Main;\n";
    s += "end Program;\n";
    return s;
}

// The NON-GENERIC derived class over `B<string>`: the inheritance clause
// names the argument outright, so the base's `T` is bound to `string` with no
// type parameter of its own to read.
const char* kNonGenericDerived =
    "module M;\n"
    "public class B<T>\n"
    "  protected _v: T;\n"
    "  public constructor(v: T) _v := v; end constructor;\n"
    "  public property PD: T\n"
    "    get => do\n"
    "      return _v;\n"
    "    end;\n"
    "  end PD;\n"
    "end B;\n"
    "public class DG: B<string>\n"
    "  public constructor(v: string) base(v); end constructor;\n"
    "  public method I(): string => this.PD;\n"
    "end DG;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "  using var d := new DG(\"abc\");\n"
    "  Console.WriteLine(d.I().Length);\n"
    "  return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The inheritance chain through an INTERMEDIATE class: `DG<Y>: Mid<Y>` over
// `Mid<X>: B<X>`, so the declaring class's instantiation is composed two
// levels up the chain.
const char* kIntermediateClass =
    "module M;\n"
    "public class B<T>\n"
    "  protected _v: T;\n"
    "  public constructor(v: T) _v := v; end constructor;\n"
    "  public property PD: T\n"
    "    get => do\n"
    "      return _v;\n"
    "    end;\n"
    "  end PD;\n"
    "end B;\n"
    "public class Mid<X>: B<X>\n"
    "  public constructor(v: X) base(v); end constructor;\n"
    "end Mid;\n"
    "public class DG<Y>: Mid<Y>\n"
    "  public constructor(v: Y) base(v); end constructor;\n"
    "  public method I(): Y => this.PD;\n"
    "end DG;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var d := new DG<string>(\"abc\");\n"
    "    Console.WriteLine(d.I().Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ── THE ISSUE'S OWN REPRO (the `this` receiver) ──────────────────────────────
//
// §12 / §14.1 (v0.361): `DG<X>: B<X>` binds `B`'s `T` to `X`, so the read
// `this.PD` is a `string`. Before the fix the module did not compile at all
// (the IR-verification failure above); the expected output is its length.
BEZEL_TEST(inherited_block_getter_self_receiver_10664,
           issue_repro_inherited_block_getter_through_this) {
    auto r = runAot(program("this.PD"));
    expectOutput(r, 0, "3\n");
}

// ── THE `base` RECEIVER ──────────────────────────────────────────────────────
//
// §12.3 (v0.361): `base.Name` names the BASE class's member, so `base.PD` is
// `B`'s getter read at `B`'s instantiation — the same substitution the
// `this` spelling needs.
BEZEL_TEST(inherited_block_getter_self_receiver_10664,
           issue_repro_inherited_block_getter_through_base) {
    auto r = runAot(program("base.PD"));
    expectOutput(r, 0, "3\n");
}

// ── THE BARE NAME ───────────────────────────────────────────────────────────
//
// A bare member name is the implicit `this` (§2.7): the read has no receiver
// expression at all, so it is the shape where nothing installed a
// substitution for the getter's instantiation.
BEZEL_TEST(inherited_block_getter_self_receiver_10664,
           issue_repro_inherited_block_getter_bare_name) {
    auto r = runAot(program("PD"));
    expectOutput(r, 0, "3\n");
}

// ── A DERIVED CLASS WITH NO TYPE PARAMETER OF ITS OWN ───────────────────────
//
// §14.1 (v0.361): `DG: B<string>` binds `B`'s `T` to `string` outright. The
// reading class has no parameter of its own, so the substitution cannot come
// from the reading class's own vocabulary at all.
BEZEL_TEST(inherited_block_getter_self_receiver_10664,
           issue_repro_inherited_block_getter_in_non_generic_derived_class) {
    auto r = runAot(std::string(kNonGenericDerived));
    expectOutput(r, 0, "3\n");
}

// ── THE INHERITANCE CHAIN THROUGH AN INTERMEDIATE CLASS ──────────────────────
//
// §12 (v0.361): a class inherits its base's members, and so does a class
// derived from a DERIVED class: `DG<Y>: Mid<Y>` over `Mid<X>: B<X>` binds `B`'s
// `T` to `Y` TWO levels up the chain. The declaring class's instantiation is
// therefore composed along the chain, not read from the reading class's own
// vocabulary.
BEZEL_TEST(inherited_block_getter_self_receiver_10664,
           issue_repro_inherited_block_getter_through_an_intermediate_class) {
    auto r = runAot(std::string(kIntermediateClass));
    expectOutput(r, 0, "3\n");
}
