// fix #8678 (§14.2, v0.361): a LOCAL override of an IMPORTED generic-class
// chain whose INTERMEDIATE override omits the inherited `where` clause.
//
// WHAT THE SPEC REQUIRES. §14.2 (*Constraints on overrides and interface
// implementations*): "An `override` of a generic method, and a method
// implementing a generic interface method ..., inherits the overridden or
// implemented declaration's constraints. Omitting the `where` clauses is the
// recommended spelling and means exactly the inherited set." §14.2's
// constraint check fires at the instantiation site (§14.1), on the full
// substitution.
//
// THE DEFECT. The chain is `G2<W>: G<W>`, where `G<X>` declares
// `public virtual method Y<S>(a: S): int where S: IBox<X>` and `G2`'s
// override OMITS the clause. The importing module declares `class D: G2<Num>`
// with an override that omits the clause too, and calls `d.Y(new Q())` with a
// `Q` that does not implement `IBox<Num>`.
//
// Two independent defects made that call ADMITTED:
//
//  1. THE IMPORT SIDE (§14.2, v0.361). The importer's read of an inherited
//     constraint set (`ExprTC::inheritedConstraintSets`) took the AST arm for
//     the imported intermediate override — but an IMPORTED member's `decl` is
//     a RECONSTRUCTION artifact (a method stub, or the re-parsed body), and
//     it carries NO `where` clause: the constraint set rides the WIRE in the
//     module side table (`ModuleLoader`, #2391). Reading the reconstruction
//     said "this level OMITS the clause", the climb looked for a same-module
//     ancestor (an imported member has none — no override witness is recorded
//     for it), the climb ended in an EMPTY set, and the inherited constraint
//     was silently dropped. The importer then read the side table only when
//     the imported member had NO reconstruction at all — an accident of
//     whether the exporter shipped the method's body.
//
//  2. THE EXPORT SIDE (§14.2, v0.361). The exporter's inherited set is
//     copied VERBATIM from the BASE's scope, so `G2`'s override exported the
//     bound `IBox<X>` — `X` is `G`'s parameter, and `G2`'s scope has `W`
//     (`G2<W>: G<W>` binds `G`'s `X` to `G2`'s `W`). The artifact therefore
//     named a type parameter that does NOT EXIST in the deriving class, and
//     the importer read a bound it could not resolve: the §14.2 check at the
//     call site decided nothing, and a type argument that violates the bound
//     was admitted.
//
// MEASURED (the issue's own two-module repro, `r30-c1`): the app COMPILED and
// printed 5; the IDENTICAL declarations in ONE module were rejected with
// "type argument `Q` does not satisfy the constraint `where S: IBox` (§14.2)".
// After the fix both reject with that same diagnostic (since fix #10454 the
// bound is named with its type argument — `where S: IBox<Num>` — which is the
// SAME bound the chain inherits at `D: G2<Num>`).
//
// The harness is `bezel::test::runAotModules` — the multi-module AOT oracle
// (#6379): the same run half `runAot` uses and the same forked compile half,
// so a two-module program is judged by exactly the rule a one-module program
// is. `ran == false` on a REJECT, with the driver's own captured stderr in
// `r.diagnostics`.

#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The dependency — the issue's repro, VERBATIM (issue #8678's body).
const char* kLib =
    "module Dep; "
    "public interface IBox<T> "
    "  static method Make(): owned T; "
    "end IBox; "
    "public class Num: IBox<Num> "
    "  public constructor() "
    "  end constructor; "
    "  public static method Make(): owned Num => new Num(); "
    "end Num; "
    "public class G<X> "
    "  public constructor() "
    "  end constructor; "
    "  public virtual method Y<S>(a: S): int where S: IBox<X> => 1; "
    "end G; "
    "public class G2<W>: G<W> "
    "  public constructor() "
    "  end constructor; "
    "  public override method Y<S>(a: S): int => 2; "
    "end G2; ";

// The importer — the issue's repro, VERBATIM. `Q` does not implement
// `IBox<Num>`, so `d.Y(new Q())` violates the constraint `G.Y` declared and
// `G2.Y` / `D.Y` inherited.
const char* kApp =
    "module App; "
    "import Dep; "
    "class Q "
    "  public constructor() "
    "  end constructor; "
    "end Q; "
    "class D: G2<Num> "
    "  public constructor() "
    "  end constructor; "
    "  public override method Y<S>(a: S): int => 5; "
    "end D; "
    "class P "
    "  public static method Main(): int "
    "    var d := new D(); "
    "    Console.WriteLine(d.Y(new Q())); "
    "    return 0; "
    "  end Main; "
    "end P; ";

// The importer of the SECOND shape: the type argument satisfies the
// INTERFACE but not the bound's own type ARGUMENT. `SB` implements
// `IBox<SB>`, so it does NOT conform to `IBox<Num>` — the bound the chain
// inherits, read at `D: G2<Num>`. This is the shape the export-side half of
// the fix carries: with the artifact naming the BASE's parameter (`IBox<X>`)
// the importer could not resolve the bound at all and admitted the call.
const char* kAppWrongArg =
    "module App; "
    "import Dep; "
    "public class SB: IBox<SB> "
    "  public constructor() "
    "  end constructor; "
    "  public static method Make(): owned SB => new SB(); "
    "end SB; "
    "class D: G2<Num> "
    "  public constructor() "
    "  end constructor; "
    "  public override method Y<S>(a: S): int => 5; "
    "end D; "
    "class P "
    "  public static method Main(): int "
    "    var d := new D(); "
    "    Console.WriteLine(d.Y<SB>(new SB())); "
    "    return 0; "
    "  end Main; "
    "end P; ";

JitResult compileAndRun8678(const std::string& libSrc,
                            const std::string& appSrc) {
    return runAotModules({ModuleSource{"Dep", libSrc},
                          ModuleSource{"App", appSrc}},
                         "App");
}

// True iff the rejection names the §14.2 constraint diagnostic. The oracle
// fills `r.diagnostics` with the driver's own captured stderr, so the
// message is the one a user reads.
bool hasSection142ConstraintDiagnostic(const JitResult& r,
                                       const std::string& typeArg) {
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("does not satisfy the constraint") ==
            std::string::npos)
            continue;
        if (d.message.find("14.2") == std::string::npos) continue;
        // The rejection must name the offending TYPE ARGUMENT, so the row
        // pins that the call was refused for the inherited constraint and
        // not for some unrelated reason.
        if (d.message.find("`" + typeArg + "`") == std::string::npos) continue;
        return true;
    }
    return false;
}

}  // namespace

// ===========================================================================
// T1 — ★ THE REPRO (issue #8678's literal two-module program). The importer's
// call violates the constraint the imported chain inherited, so the importer
// must be REJECTED with the §14.2 diagnostic.
//
// Pre-fix (r30-c1): the app COMPILED and printed 5 — `r.ran == true`, no
// diagnostic.
// Post-fix: rejected at the call, with "type argument `Q` does not satisfy
// the constraint `where S: IBox<Num>` (§14.2)" (since fix #10454 the bound is
// named with its type argument) — the SAME diagnostic the identical
// declarations in ONE module produce.
// // per §14.2 (v0.361)
// ===========================================================================
BEZEL_TEST(xmod_override_omitted_where_generic_chain_8678,
           imported_generic_chain_inherited_where_is_enforced) {
    JitResult r = compileAndRun8678(kLib, kApp);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(hasSection142ConstraintDiagnostic(r, "Q"));
}

// ===========================================================================
// T2 — the bound's own TYPE ARGUMENT is enforced too. `SB` implements
// `IBox<SB>`, so it does not conform to the inherited `IBox<Num>`; the
// importer must reject the call, exactly as the same-module twin does.
//
// Pre-fix (r30-c1): the app COMPILED — the artifact's bound named the BASE's
// parameter (`IBox<X>`), which the importer could not resolve, so the §14.2
// check decided nothing.
// Post-fix: rejected with the §14.2 diagnostic.
// // per §14.2 (v0.361)
// ===========================================================================
BEZEL_TEST(xmod_override_omitted_where_generic_chain_8678,
           imported_generic_chain_inherited_where_argument_is_enforced) {
    JitResult r = compileAndRun8678(kLib, kAppWrongArg);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(hasSection142ConstraintDiagnostic(r, "SB"));
}

// ===========================================================================
// SAME-NAMED CLASS PARAMETERS ACROSS LEVELS (fix-forward of the first #8678
// fix, which keyed the owner's ancestor bindings by parameter NAME and kept
// the nearest one).
//
// The exported inherited bound is copied VERBATIM from the class that WRITES
// the clause, so a name in it means THAT class's parameter. When two levels
// of the chain reuse a name (`K`, `X`: extremely common), the bound must be
// carried up the chain one base clause at a time, each level's parameters
// mapped positionally to that clause's arguments. The reference verdict is the
// ONE-MODULE twin of the same declarations (§14.2: "the inherited set is read
// under the overridden base's substitution").
// ===========================================================================

namespace {

// Shape K/V: `G<K>` writes `where S: IBox<K>`; `G2<K, V>: G<V>` reuses `K`
// for a DIFFERENT position; `G3: G2<Num, Str2>`. The bound on every override
// below `G` is `IBox<Str2>` (G's `K` is G2's `V`, which G3 binds to Str2),
// NOT `IBox<Num>` (G2's own `K`).
const char* kLibKV =
    "module Dep; "
    "public interface IBox<T> "
    "  static method Make(): owned T; "
    "end IBox; "
    "public class Num: IBox<Num> "
    "  public constructor() "
    "  end constructor; "
    "  public static method Make(): owned Num => new Num(); "
    "end Num; "
    "public class Str2: IBox<Str2> "
    "  public constructor() "
    "  end constructor; "
    "  public static method Make(): owned Str2 => new Str2(); "
    "end Str2; "
    "public class G<K> "
    "  public constructor() "
    "  end constructor; "
    "  public virtual method Y<S>(a: S): int where S: IBox<K> => 1; "
    "end G; "
    "public class G2<K, V>: G<V> "
    "  public constructor() "
    "  end constructor; "
    "  public override method Y<S>(a: S): int => 2; "
    "end G2; "
    "public class G3: G2<Num, Str2> "
    "  public constructor() "
    "  end constructor; "
    "  public override method Y<S>(a: S): int => 3; "
    "end G3; ";

// Shape Wrap: `G<X>` writes `where S: IBox<X>`; `G2<X>: G<Wrap<X>>` reuses
// `X` and binds G's `X` to a NON-identity type; `G3: G2<Num>`. The bound is
// `IBox<Wrap<Num>>`.
const char* kLibWrap =
    "module Dep; "
    "public interface IBox<T> "
    "  static method Make(): owned T; "
    "end IBox; "
    "public class Num: IBox<Num> "
    "  public constructor() "
    "  end constructor; "
    "  public static method Make(): owned Num => new Num(); "
    "end Num; "
    "public class Wrap<T> "
    "  public constructor() "
    "  end constructor; "
    "end Wrap; "
    "public class Wn: IBox<Wrap<Num>> "
    "  public constructor() "
    "  end constructor; "
    "  public static method Make(): owned Wrap<Num> => new Wrap<Num>(); "
    "end Wn; "
    "public class G<X> "
    "  public constructor() "
    "  end constructor; "
    "  public virtual method Y<S>(a: S): int where S: IBox<X> => 1; "
    "end G; "
    "public class G2<X>: G<Wrap<X>> "
    "  public constructor() "
    "  end constructor; "
    "  public override method Y<S>(a: S): int => 2; "
    "end G2; "
    "public class G3: G2<Num> "
    "  public constructor() "
    "  end constructor; "
    "  public override method Y<S>(a: S): int => 3; "
    "end G3; ";

// The importer: a local override of the imported leaf `G3`, calling `Y` with
// `arg`.
std::string appCalling(const std::string& arg) {
    return "module App; import Dep; "
           "class D: G3 "
           "  public constructor() "
           "  end constructor; "
           "  public override method Y<S>(a: S): int => 5; "
           "end D; "
           "class P "
           "  public static method Main(): int "
           "    var d := new D(); "
           "    Console.WriteLine(d.Y(" + arg + ")); "
           "    return 0; "
           "  end Main; "
           "end P; ";
}

}  // namespace

// The legal call: `Str2` implements `IBox<Str2>`, the bound the chain
// inherits. Pre-fix-forward (tip 495b2e2f2) this LEGAL program was REJECTED:
// the bound was rewritten with G2's `K` (= Num) instead of G's (= Str2).
BEZEL_TEST(xmod_override_omitted_where_generic_chain_8678,
           same_named_class_parameter_across_levels_legal_argument_admitted) {
    JitResult r = compileAndRun8678(kLibKV, appCalling("new Str2()"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
}

// The violating call: `Num` implements `IBox<Num>`, not the inherited
// `IBox<Str2>`. Pre-fix-forward it was ADMITTED (the bound read `IBox<Num>`,
// so `Num` satisfied it); the one-module twin REJECTS it.
BEZEL_TEST(xmod_override_omitted_where_generic_chain_8678,
           same_named_class_parameter_across_levels_violating_argument_rejected) {
    JitResult r = compileAndRun8678(kLibKV, appCalling("new Num()"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(hasSection142ConstraintDiagnostic(r, "Num"));
}

// Non-identity binding of a reused name: the inherited bound is
// `IBox<Wrap<Num>>`. `Num` violates it. Pre-fix-forward: ADMITTED (the
// importer bound G's `X` to G3's `Num` directly, skipping `G<Wrap<X>>`).
BEZEL_TEST(xmod_override_omitted_where_generic_chain_8678,
           same_named_class_parameter_non_identity_binding_violating_rejected) {
    JitResult r = compileAndRun8678(kLibWrap, appCalling("new Num()"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(hasSection142ConstraintDiagnostic(r, "Num"));
}

// ... and `Wn` (implements `IBox<Wrap<Num>>`) is the legal argument.
// Pre-fix-forward: REJECTED.
BEZEL_TEST(xmod_override_omitted_where_generic_chain_8678,
           same_named_class_parameter_non_identity_binding_legal_admitted) {
    JitResult r = compileAndRun8678(kLibWrap, appCalling("new Wn()"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
}

// ===========================================================================
// THE WRITER'S METHOD TYPE PARAMETERS (fix-forward 2 of #8678; review
// rev-m46-ff1).
//
// The exported inherited bound is written in the scope of the METHOD that
// writes the clause: a name in it is that method's own type parameter or a
// parameter of its class. §14.2 reads the inherited set "under the ...
// overridden base's substitution, its method type parameters renamed
// positionally", so the exporter renames the writer's method type parameters
// to the exporting override's own, in the same substitution as the class
// parameters. Without the rename the bound kept the writer's name, and the
// importer resolved it in the exporting class's scope — where a CLASS
// parameter of the same name (extremely common: `T`) took it. The reference
// verdict is the ONE-MODULE twin of the same declarations.
// ===========================================================================

namespace {

// Shape F-bound: `Repo<K>.Max<T> where T: IComparable<T>`; `Mid<T>: Repo<T>`
// omits the clause and renames its method parameter to `W`, so `Mid`'s CLASS
// parameter is the writer's METHOD parameter's name. The inherited bound of
// `Mid.Max<W>` is `IComparable<W>`, NOT `IComparable<T>` (= `Mid`'s `T`).
const char* kLibFBound =
    "module Dep; "
    "public class QI: IComparable<int> "
    "  public constructor() "
    "  end constructor; "
    "  public method CompareTo(other: int): int => 0; "
    "end QI; "
    "public class Repo<K> "
    "  public constructor() "
    "  end constructor; "
    "  public virtual method Max<T>(a: T): int where T: IComparable<T> => 1; "
    "end Repo; "
    "public class Mid<T>: Repo<T> "
    "  public constructor() "
    "  end constructor; "
    "  public override method Max<W>(a: W): int => 2; "
    "end Mid; ";

std::string appCallingFBound(const std::string& arg) {
    return "module App; import Dep; "
           "class D: Mid<int> "
           "  public constructor() "
           "  end constructor; "
           "  public override method Max<V>(a: V): int => 5; "
           "end D; "
           "class P "
           "  public static method Main(): int "
           "    var d := new D(); "
           "    Console.WriteLine(d.Max(" + arg + ")); "
           "    return 0; "
           "  end Main; "
           "end P; ";
}

// Shape self-bound: `G<X>.Y<S> where S: IBox<S>`; `G2<S>: G<S>` renames its
// method parameter to `R`; the importer's `D: G2<Num>` renames it to `T`. The
// inherited bound is `IBox<R>` at `G2` (the argument's own box), NOT
// `IBox<S>` read as `G2`'s class `S` (= `Num`).
const char* kLibSelfBound =
    "module Dep; "
    "public interface IBox<T> "
    "  static method Make(): owned T; "
    "end IBox; "
    "public class Num: IBox<Num> "
    "  public constructor() "
    "  end constructor; "
    "  public static method Make(): owned Num => new Num(); "
    "end Num; "
    "public class Str2: IBox<Str2> "
    "  public constructor() "
    "  end constructor; "
    "  public static method Make(): owned Str2 => new Str2(); "
    "end Str2; "
    "public class Fo: IBox<Num> "
    "  public constructor() "
    "  end constructor; "
    "  public static method Make(): owned Num => new Num(); "
    "end Fo; "
    "public class G<X> "
    "  public constructor() "
    "  end constructor; "
    "  public virtual method Y<S>(a: S): int where S: IBox<S> => 1; "
    "end G; "
    "public class G2<S>: G<S> "
    "  public constructor() "
    "  end constructor; "
    "  public override method Y<R>(a: R): int => 2; "
    "end G2; ";

std::string appCallingSelfBound(const std::string& arg) {
    return "module App; import Dep; "
           "class D: G2<Num> "
           "  public constructor() "
           "  end constructor; "
           "  public override method Y<T>(a: T): int => 5; "
           "end D; "
           "class P "
           "  public static method Main(): int "
           "    var d := new D(); "
           "    Console.WriteLine(d.Y(" + arg + ")); "
           "    return 0; "
           "  end Main; "
           "end P; ";
}

}  // namespace

// The legal call: `string` implements `IComparable<string>`. Pre-fix-forward
// (96c458479) REJECTED: "type argument `string` does not satisfy the
// constraint `where V: IComparable`" (the bound read `IComparable<int>`).
BEZEL_TEST(xmod_override_omitted_where_generic_chain_8678,
           method_param_renamed_over_same_named_class_param_legal_admitted) {
    JitResult r = compileAndRun8678(kLibFBound, appCallingFBound("\"s\""));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
}

// The violating call: `QI` implements `IComparable<int>`, not the inherited
// `IComparable<QI>`. Pre-fix-forward ADMITTED (the misread bound
// `IComparable<int>` is exactly what `QI` implements); the one-module twin
// REJECTS it.
BEZEL_TEST(xmod_override_omitted_where_generic_chain_8678,
           method_param_renamed_over_same_named_class_param_violating_rejected) {
    JitResult r = compileAndRun8678(kLibFBound, appCallingFBound("new QI()"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(hasSection142ConstraintDiagnostic(r, "QI"));
}

// The self-bound legal call: `Str2` implements `IBox<Str2>`. Pre-fix-forward
// REJECTED (the bound read `IBox<Num>`).
BEZEL_TEST(xmod_override_omitted_where_generic_chain_8678,
           self_bound_method_param_over_same_named_class_param_legal_admitted) {
    JitResult r = compileAndRun8678(kLibSelfBound,
                                    appCallingSelfBound("new Str2()"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
}

// The self-bound violating call: `Fo` implements `IBox<Num>`, not
// `IBox<Fo>`. Pre-fix-forward ADMITTED (silent acceptance; the one-module
// twin REJECTS it).
BEZEL_TEST(xmod_override_omitted_where_generic_chain_8678,
           self_bound_method_param_over_same_named_class_param_violating_rejected) {
    JitResult r = compileAndRun8678(kLibSelfBound,
                                    appCallingSelfBound("new Fo()"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(hasSection142ConstraintDiagnostic(r, "Fo"));
}
