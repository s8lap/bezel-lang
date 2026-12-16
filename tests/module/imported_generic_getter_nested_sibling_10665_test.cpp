// Regression test for #10665 — an IMPORTED generic class's expression-bodied
// property whose body reads a SIBLING property in a CALL-ARGUMENT position
// (`public property PN: T => this.Id(this.PA);`) failed at the READER with
//     internal: lowerExpr returned null for call argument in buildOrderedArgs
//     — #1386
// (three times, once per generic instantiation site), while the single-module
// twin of the very same two classes compiled and ran.
//
// WHAT THE DOCUMENTS REQUIRE. spec §2.8.2: "Cross-module use of a public
// generic is not restricted relative to same-module use. … An external
// instantiation behaves identically to a same-module instantiation of the same
// generic at the same arguments." (§2.8.2 rule 2, *Instantiate*.) The importer
// therefore has to reproduce the exported getter's semantics — the whole
// exported body, sibling reads included — not report an internal error.
//
// THE DEFECT was in the IMPORTER's symbol remap, not in the call lowering.
//
// An imported GENERIC class's expression-bodied property rides the wire as
// source text (`propertyBodyText`, ModuleMetadataBuilder.cpp — #2893) and the
// importer RE-PARSES it in a fresh SemaContext
// (ModuleLoader.cpp's `parseAndAttachPropertyBody`). The synthetic source
// declares every SIBLING property as a signature-only stub
// (`buildSyntheticPropertySource`), so a nested sibling read (`this.PA`) binds
// to a FRESH PropertySymbol that `mainCtx` knows nothing about.
//
// `parseAndAttachPropertyBody`'s remap loop had arms for ConstMemberSymbol,
// FieldSymbol, MethodSymbol, LocalSymbol and ParameterSymbol — and NONE for
// PropertySymbol — so the binding was DROPPED. Codegen's computed-getter arm
// (`computedGetterOf(ctx_.exprSymbol(*ma))`, LlvmBackend_Exprs.cpp) then found
// no symbol, the read lowered to `nullptr`, and the enclosing CALL ARGUMENT was
// `nullptr` — the #1386 ICE at LlvmBackend_Assign.cpp's `buildOrderedArgs`,
// which is where the null is DETECTED, not where it is caused.
//
// WHY A READ OF THE SIBLING ALONE WORKED: that getter's body names a METHOD
// (`this.Get()`), and the MethodSymbol arm remapped it. The nested shape is the
// first one that names a PROPERTY.
//
// The fix binds a sibling-property read to the IMPORTED PropertySymbol (the
// one whose own re-parsed body `parseAndAttachPropertyBody` attaches), so the
// read is lowered from the sibling's real body — the same semantics the
// exporter compiled.
//
// ORACLE: `runAotModulesChecked` (tests/support/aot_support.hpp) — the
// two-module AOT oracle: fork-isolated compile of the dependency and of the
// importer, native link, native exec, with generated-code ASan and
// LeakSanitizer ON (`detect_leaks=1:exitcode=99:abort_on_error=0`). A leak, a
// double-free or a use-after-free in the inlined getter body fails the row
// through `r.ran` — which every row asserts FIRST and unconditionally.
//
// The SINGLE-MODULE twin is deliberately NOT a row here: it is green on the
// base too (the local path never re-parses a body), so per lane-contract §7 it
// belongs to the conformance corpus, not to the gtest suite. It is in the
// lane's probe directory under `corpus-candidates/`.

#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

namespace {

// The exported library: a generic class whose properties are expression-bodied,
// one of which reads a SIBLING property in a call-argument position.
//
//   PF / PS  — a FIELD READ (of a T-typed field / of a string field)
//   PC       — a COMPUTED string (`this._s + "!"`)
//   PQ       — a FRESH string (`this._s.Substring(1)`)
//   NF/NS/NC/NQ — the NESTED shape: a getter whose body reads a sibling
//                 getter in a call-argument position.
const char* kLib10665 =
    "module Lib10665; "
    "public class Box<T> "
    "  protected _v: T; "
    "  protected _s: string; "
    "  public constructor(v: T) "
    "    _v := v; "
    "    _s := \"abc\"; "
    "  end constructor; "
    "  public method Get(): T "
    "    return _v; "
    "  end Get; "
    "  public method Id(x: T): T "
    "    return x; "
    "  end Id; "
    "  public method IdS(x: string): string "
    "    return x; "
    "  end IdS; "
    "  public property PF: T => this._v; "
    "  public property PS: string => this._s; "
    "  public property PC: string => this._s + \"!\"; "
    "  public property PQ: string => this._s.Substring(1); "
    "  public property NF: T => this.Id(this.PF); "
    "  public property NS: string => this.IdS(this.PS); "
    "  public property NC: string => this.IdS(this.PC); "
    "  public property NQ: string => this.IdS(this.PQ); "
    "end Box; ";

// The two-module build. The DEPENDENCY MODULE NAME is a parameter (the
// harness matches a module to its `import` by NAME).
JitResult run10665(const std::string& libName, const std::string& libSrc,
                   const std::string& appSrc) {
    return runAotModulesChecked({ModuleSource{libName, libSrc},
                                 ModuleSource{"App", appSrc}},
                                "App");
}

}  // namespace

// The issue's own repro: an app-local DERIVED class reads the imported
// generic's nested getter through a SELF receiver (`this.PN`), and the typed
// receiver (`b: B<X>`) reads it directly. Both failed with the #1386 ICE on
// the base; both must now run and answer 3 ("abc".Length).
//
// The value is READ (not merely compiled): a body that lowered to a null
// argument and then to a zero would still "compile" on a wrong fix, so the
// row asserts the printed length.
BEZEL_TEST(imported_generic_getter_nested_sibling_10665,
           imported_nested_getter_over_sibling_runs_spec_2_8_2) {
    std::string appSrc =
        "module App; "
        "import Lib10665; "
        "public class DG<X>: Box<X> "
        "  public constructor(v: X) base(v); end constructor; "
        "  public method I(): X => this.NF; "
        "end DG; "
        "public class Program "
        "  public static method Main(): int "
        "    using var d := new DG<string>(\"abc\"); "
        "    Console.WriteLine(d.I().Length); "
        "    using var b: Box<string> := new Box<string>(\"abc\"); "
        "    Console.WriteLine(b.NF.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;";

    JitResult r = run10665("Lib10665", kLib10665, appSrc);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n3\n"));
}

// The value-KIND matrix: the sibling getter the nested property reads returns
// (a) a FIELD READ, (b) a COMPUTED string, (c) a FRESH string — and the
// generic is instantiated at `T = string` and at `T = Object`.
//
// The fresh-string cells are the ownership surface: `this._s + "!"` and
// `this._s.Substring(1)` each produce a NEW string the caller owns
// (§28.3), and the getter is INLINED at the reader across the module
// boundary — so this row is also the ASan/LSan arm: a leaked or double-freed
// temporary in the inlined body fails it through `r.ran`.
//
// Expected lengths: "abc" → 3, "abc!" → 4, "bc" → 2.
BEZEL_TEST(imported_generic_getter_nested_sibling_10665,
           imported_nested_getter_value_kinds_spec_2_8_2) {
    std::string appSrc =
        "module App; "
        "import Lib10665; "
        "public class Program "
        "  public static method Main(): int "
        "    using var b: Box<string> := new Box<string>(\"abc\"); "
        "    Console.WriteLine(b.PF.Length); "
        "    Console.WriteLine(b.PS.Length); "
        "    Console.WriteLine(b.PC.Length); "
        "    Console.WriteLine(b.PQ.Length); "
        "    Console.WriteLine(b.NF.Length); "
        "    Console.WriteLine(b.NS.Length); "
        "    Console.WriteLine(b.NC.Length); "
        "    Console.WriteLine(b.NQ.Length); "
        "    using var o: Box<Object> := new Box<Object>(\"abc\"); "
        "    Console.WriteLine(o.NF.ToString().Length); "
        "    Console.WriteLine(o.NC.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;";

    JitResult r = run10665("Lib10665", kLib10665, appSrc);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("3\n3\n4\n2\n3\n3\n4\n2\n3\n4\n"));
}
