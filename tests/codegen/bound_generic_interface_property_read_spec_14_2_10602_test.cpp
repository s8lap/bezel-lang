// Regression tests for #10602: a PROPERTY read through a type-parameter BOUND
// that names a GENERIC interface (`e.P`, `e: E`, `where E: IHas<string>`) is
// typed at the interface's own ERASED type parameter (`T`, the §14.1 `i32`
// placeholder) instead of at the BOUND's instantiation, so the module fails
// IR verification ("Function return type does not match operand type of
// return inst! ret i32 %7") and a local bound from the read has no member to
// read.
//
// Spec §14.2 (v0.361): "Inside the generic body, T's surface includes IFoo's
// members" — so `e.P` under `where E: IHas<string>` reads
// `IHas<string>.P`, whose declared type is `string` (§23.3), NOT the
// interface's own `T`.
//
// The DEFECT is in the SEMANTIC half: the property member's type was
// substituted against the RECEIVER's concrete arguments
// (`substituteMemberType`), and a bare type-parameter receiver has none, so
// the read kept the interface's own `T`. The fix reads the BOUND's own
// arguments through the ONE §14.2 walk the bound CALL's result is read at
// (`constraintReceiverSubst`, fix #10097's map), so the property read and the
// method call answer the SAME type at the same bound.
//
// This is the `.` spelling's twin of #10641 (the `?.` spelling), whose
// codegen half is fixed by `d043a0e8d`.
//
// per §14.2, §23.3, v0.361, #10602
//
// The ADMITTING TWINS of these rows — the same shapes with a legal value (a
// DIRECT interface receiver, a NON-generic-interface bound, a value-typed
// member at a bound, the METHOD twin through the bound) — are green on the
// base and on this tip, so they are NOT gtest rows (a row that is green on
// the base pins nothing). They are left in the lane's probe directory under
// `corpus-candidates/` for the harvest lane.

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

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

// The module (the generic interface and its implementer) and the caller (the
// generic method that reads the property THROUGH ITS BOUND). `IHas<T>` is a
// GENERIC interface and `P: T` is declared at the interface's own type
// parameter — the shape the issue's repro has.
const char* kModuleAndCaller =
    "module M;\n"
    "public interface IHas<T>\n"
    "  readonly property P: T;\n"
    "end IHas;\n"
    "public class CS: IHas<string>\n"
    "  protected _v: string;\n"
    "  public constructor(v: string) _v := v; end constructor;\n"
    "  public property P: string => _v;\n"
    "end CS;\n"
    "public class Program\n"
    "  static method ViaB<E>(e: E): string where E: IHas<string>\n"
    "    return e.P;\n"
    "  end ViaB;\n"
    "  public static method Main(): int\n"
    "    using var d := new CS(\"abc\");\n"
    "    Console.WriteLine(Program.ViaB(d));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The read bound to a LOCAL: the local's type is INFERRED from the read, so
// it is the read's SEMANTIC type that decides the local's type — the erased
// `T` gave the local an `i32` slot and `r.Length` had no member to read.
const char* kLocalBinding =
    "module M;\n"
    "public interface IHas<T>\n"
    "  readonly property P: T;\n"
    "end IHas;\n"
    "public class CS: IHas<string>\n"
    "  protected _v: string;\n"
    "  public constructor(v: string) _v := v; end constructor;\n"
    "  public property P: string => _v;\n"
    "end CS;\n"
    "public class Program\n"
    "  static method Len<E>(e: E): int where E: IHas<string>\n"
    "    var r := e.P;\n"
    "    return r.Length;\n"
    "  end Len;\n"
    "  public static method Main(): int\n"
    "    using var d := new CS(\"abc\");\n"
    "    Console.WriteLine(Program.Len(d));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The two-parameter interface: `A` and `B` are DISTINCT types, so a read of
// the SECOND member pins that the substitution binds each interface type
// parameter to ITS OWN bound argument.
const char* kTwoParamModuleAndCaller =
    "module M;\n"
    "public interface IPair<A, B>\n"
    "  readonly property First: A;\n"
    "  readonly property Second: B;\n"
    "end IPair;\n"
    "public class CS: IPair<int, string>\n"
    "  protected _v: string;\n"
    "  protected _k: int := 0;\n"
    "  public constructor(v: string) _v := v; end constructor;\n"
    "  public property First: int => 7;\n"
    "  public property Second: string => _v;\n"
    "end CS;\n"
    "public class Program\n"
    "  static method DF<E>(e: E): int where E: IPair<int, string>\n"
    "    return e.First;\n"
    "  end DF;\n"
    "  static method DS<E>(e: E): string where E: IPair<int, string>\n"
    "    return e.Second;\n"
    "  end DS;\n"
    "  public static method Main(): int\n"
    "    using var d := new CS(\"s\");\n"
    "    Console.WriteLine(Program.DF(d));\n"
    "    Console.WriteLine(Program.DS(d));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ── THE ISSUE'S OWN REPRO (one module) ───────────────────────────────────────
//
// §14.2 / §23.3 (v0.361): the read through the bound is `IHas<string>.P`, a
// `string`. Before the fix the module did not compile at all (the IR
// verification failure above); the expected output is the property's value.
BEZEL_TEST(bound_generic_interface_property_read_10602,
           issue_repro_property_read_through_bound) {
    auto r = runAot(std::string(kModuleAndCaller));
    expectOutput(r, 0, "abc\n");
}

// ── THE READ BOUND TO A LOCAL ───────────────────────────────────────────────
//
// The local's type is INFERRED from the read, so the read's SEMANTIC type
// decides it: at the bound the read is a `string`, and `r.Length` is its
// length. Before the fix the local was typed at the erased `T` and the
// length read failed to lower (a degraded zero).
BEZEL_TEST(bound_generic_interface_property_read_10602,
           issue_repro_read_bound_to_a_local) {
    auto r = runAot(std::string(kLocalBinding));
    expectOutput(r, 0, "3\n");
}

// ── THE ISSUE'S OWN REPRO (cross-module) ─────────────────────────────────────
//
// The same read with the interface and the class in an IMPORTED module: the
// property is an IMPORTED one, so its declared type rides the wire-loaded
// member type instead of a local `ast::PropertyDecl` — the same substitution,
// one source of the declared type apart. MEASURED on the base: the same
// IR-verification failure.
BEZEL_TEST(bound_generic_interface_property_read_10602,
           issue_repro_cross_module_property_read_through_bound) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", R"BZ(
module Lib;
public interface IHas<T>
  readonly property P: T;
end IHas;
public class CS: IHas<string>
  protected _v: string;
  public constructor(v: string) _v := v; end constructor;
  public property P: string => _v;
end CS;
)BZ"});
    mods.push_back({"App", R"BZ(
module App;
import Lib;
public class Program
  static method ViaB<E>(e: E): string where E: Lib.IHas<string>
    return e.P;
  end ViaB;
  public static method Main(): int
    using var d := new Lib.CS("abc");
    Console.WriteLine(Program.ViaB(d));
    return 0;
  end Main;
end Program;
)BZ"});
    auto r = runAotModules(mods, "App");
    expectOutput(r, 0, "abc\n");
}

// ── A BOUND NAMING A TWO-PARAMETER INTERFACE ─────────────────────────────────
//
// §14.2 (v0.361): each of the interface's type parameters binds to ITS OWN
// bound argument, so the read of the SECOND member (`B` -> `string`) is a
// `string` and the read of the FIRST member (`A` -> `int`) is an `int`. A
// substitution that mixed the two up would answer `7` and `7` instead.
BEZEL_TEST(bound_generic_interface_property_read_10602,
           issue_repro_bound_over_two_parameter_interface_binds_each_argument) {
    auto r = runAot(std::string(kTwoParamModuleAndCaller));
    expectOutput(r, 0, "7\ns\n");
}
