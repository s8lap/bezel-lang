// Regression tests for #10641: a `?.` PROPERTY read through a type-parameter
// BOUND that names a GENERIC interface (`e?.Last`, `e: E?`, `where E:
// IGet<string>`) is lowered at the ERASED placeholder of the interface's own
// type parameter, and the module fails IR verification.
//
// Spec §14.2 (v0.361): "Inside the generic body, T's surface includes IFoo's
// members" — so `e?.Last` under `where E: IGet<string>` reads
// `IGet<string>.Last`, whose declared type is `string` (§23.3), NOT the
// interface's own `T`.
//
// Spec §7.5 (v0.361): "`x?.M` returns null if `x` is null; otherwise it
// performs the access. The result type is always nullable" — so the `?.`
// spelling performs the SAME access the `.` spelling performs and must be
// typed the same way.
//
// BEFORE THE FIX the `?.` interface-property dispatch derived the getter's
// return type from the interface DECLARATION's `T` (the §14.1 erased
// placeholder, an `i32`), so the dispatch was emitted `call i32 %pget(ptr %2)`
// against a witness that returns a `string` (a `ptr`), and the §7.5 lift
// built the nullable carrier of the erased `i32` (`{ i8, i32 }`) where the
// enclosing function returns the nullable `string` (a `ptr`):
//
//   Function return type does not match operand type of return inst!
//     ret { i8, i32 } %11
//   bezelc: codegen error: IR verification failed (malformed IR emitted; see
//   report above)
//
// The fix reads the §14.2 BOUND's INSTANTIATION — the same helper the bound
// CALL's dispatch reads (#10457's `boundIfaceInstArgs10457`, which walks the
// receiver's type parameter's constraint chain and composes an ancestor
// interface's instantiation) — and substitutes the interface's type
// parameters through it, so the getter call is typed as the witness really
// is.
//
// This is the `?.` TWIN of #10602 (the `.` spelling of the same read, which
// fails with `ret i32` and is NOT covered by this fix — the `.` spelling
// lowers through `lowerVirtualPropertyGet`, a different path).
//
// per §14.2, §23.3, §7.5, v0.361, #10641
//
// The ADMITTING TWINS of these rows — the same shapes with a legal value
// (a VALUE-typed member at a bound, a null receiver at a bound, a
// non-generic-interface bound, a concrete receiver, the method twin) — are
// green on the base and on this tip, so they are NOT gtest rows (a row that
// is green on the base pins nothing). They are left in the lane's probe
// directory under `corpus-candidates/` for the harvest lane, together with
// the §7.5 null-short-circuit and the value/reference distinction the rows
// above rely on.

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

// The module (the interface and the class) and the caller (the generic
// method that reads the property THROUGH ITS BOUND). `IGet<T>` is a GENERIC
// interface and `Last: T` is declared at the interface's own type parameter —
// the shape the issue's repro has.
const char* kModuleAndCaller =
    "module M;\n"
    "public interface IGet<T>\n"
    "  property Last: T;\n"
    "end IGet;\n"
    "public class CS: IGet<string>\n"
    "  private _v: string := \"z\";\n"
    "  public constructor() end constructor;\n"
    "  public property Last: string\n"
    "    get => _v;\n"
    "    set => do _v := value; end;\n"
    "  end;\n"
    "end CS;\n"
    "public class P\n"
    "  static method DN<E>(e: E?): string? where E: IGet<string>\n"
    "    return e?.Last;\n"
    "  end DN;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(DN<CS>(new CS()) ?? \"null\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end P;\n";

// The two-parameter interface: `A` and `B` are DISTINCT types, so a read of
// the SECOND member pins that the substitution binds each interface type
// parameter to ITS OWN bound argument.
const char* kTwoParamModuleAndCaller =
    "module M;\n"
    "public interface IPair<A, B>\n"
    "  property First: A;\n"
    "  property Second: B;\n"
    "end IPair;\n"
    "public class CS: IPair<int, string>\n"
    "  private _v: string := \"s\";\n"
    "  private _k: int := 0;\n"
    "  public constructor() end constructor;\n"
    "  public property First: int\n"
    "    get => 7;\n"
    "    set => do _k := value; end;\n"
    "  end;\n"
    "  public property Second: string\n"
    "    get => _v;\n"
    "    set => do _v := value; end;\n"
    "  end;\n"
    "end CS;\n"
    "public class P\n"
    "  static method DF<E>(e: E?): int? where E: IPair<int, string>\n"
    "    return e?.First;\n"
    "  end DF;\n"
    "  static method DS<E>(e: E?): string? where E: IPair<int, string>\n"
    "    return e?.Second;\n"
    "  end DS;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(DF<CS>(new CS()) ?? -1);\n"
    "    Console.WriteLine(DS<CS>(new CS()) ?? \"null\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end P;\n";

}  // namespace

// ── THE ISSUE'S OWN REPRO (one module) ───────────────────────────────────────
//
// §14.2 / §23.3 (v0.361): the `?.` read through the bound is `IGet<string>.Last`,
// a `string`. Before the fix the module did not compile at all (the IR
// verification failure above); the expected output is the property's value.
BEZEL_TEST(bound_generic_interface_optional_property_read_10641,
           issue_repro_optional_property_read_through_bound) {
    auto r = runAot(std::string(kModuleAndCaller));
    expectOutput(r, 0, "z\n");
}

// ── THE ISSUE'S OWN REPRO (cross-module) ─────────────────────────────────────
//
// The same read with the interface and the class in an IMPORTED module: the
// property is an IMPORTED one, so its declared type rides the wire-loaded
// member type instead of a local `ast::PropertyDecl` — the same substitution,
// one source of the declared type apart. MEASURED on the base: the same
// IR-verification failure.
BEZEL_TEST(bound_generic_interface_optional_property_read_10641,
           issue_repro_cross_module_optional_property_read_through_bound) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", R"BZ(
module Lib;
public interface IGet<T>
  property Last: T;
end IGet;
public class CS: IGet<string>
  private _v: string := "z";
  public constructor() end constructor;
  public property Last: string
    get => _v;
    set => do _v := value; end;
  end;
end CS;
)BZ"});
    mods.push_back({"App", R"BZ(
module App;
import Lib;
public class P
  static method DN<E>(e: E?): string? where E: Lib.IGet<string>
    return e?.Last;
  end DN;
  public static method Main(): int
    Console.WriteLine(DN<Lib.CS>(new Lib.CS()) ?? "null");
    return 0;
  end Main;
end P;
)BZ"});
    auto r = runAotModules(mods, "App");
    expectOutput(r, 0, "z\n");
}

// ── A BOUND NAMING A TWO-PARAMETER INTERFACE ─────────────────────────────────
//
// §14.2 (v0.361): each of the interface's type parameters binds to ITS OWN
// bound argument, so the read of the SECOND member (`B` -> `string`) is a
// `string` and the read of the FIRST member (`A` -> `int`) is an `int`. A
// substitution that mixed the two up would answer `7` and `7` instead.
BEZEL_TEST(bound_generic_interface_optional_property_read_10641,
           issue_repro_bound_over_two_parameter_interface_binds_each_argument) {
    auto r = runAot(std::string(kTwoParamModuleAndCaller));
    expectOutput(r, 0, "7\ns\n");
}

