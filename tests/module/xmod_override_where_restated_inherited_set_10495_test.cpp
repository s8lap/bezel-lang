// fix #10495 (spec §14.2 *Constraints on overrides and interface
// implementations*, v0.361): the CROSS-MODULE twin of the one-module
// restatement case — an `override` in the IMPORTER that restates the
// inherited `where` clause in the deriving class's scope.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, "Constraints on overrides and
// interface implementations").
//   "An `override` of a generic method ... inherits the overridden or
//   implemented declaration's constraints. Omitting the `where` clauses is
//   the recommended spelling and means exactly the inherited set; the clauses
//   may instead be restated in an equivalent form — the same constraint set
//   per type parameter, compared order-insensitively and after type-alias
//   resolution (§27.8) — for readability."
//   "the inherited set is read under the implemented interface's or overridden
//   base's substitution, its method type parameters renamed positionally".
//
// THE DEFECT. The importer's own restatement is compared against the
// IMPORTED side table's set — which the exporter re-expressed in the OWNING
// class's scope (#8678) — WITHOUT the importer's own substitution: the
// library's `G2<W>` binds `G`'s `X` to `W`, and the importer's `D: G2<Num>`
// binds `W` to `Num`, so the inherited set read at `D` is `where S:
// IBox<Num>`. The importer's restatement IS that set, and it was rejected with
// the §14.2 restatement diagnostic — the SAME verdict the identical
// declarations in ONE module got.
//
// Pre-fix (r30-c1): the app is REJECTED with "override of `Y` restates a
// `where S: ...` clause that differs from the inherited constraint set".
// Post-fix: the app compiles and prints 5 — the same verdict as the one-module
// twin in tests/sema/override_where_restated_inherited_set_10495_test.cpp.
//
// The harness is `bezel::test::runAotModules` — the multi-module AOT oracle
// (#6379): the same run half `runAot` uses and the same forked compile half,
// so a two-module program is judged by exactly the rule a one-module program
// is. `ran == false` on a REJECT, with the driver's own captured stderr in
// `r.diagnostics`.

#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The dependency — the issue's repro, VERBATIM (issue #10495's body).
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

// The importer — the issue's repro, VERBATIM: `D: G2<Num>` restates the
// inherited clause in ITS OWN scope (`where S: IBox<Num>`), which is the
// library's `G.Y` set read through `G2<W>: G<W>` (X := W) and `D: G2<Num>`
// (W := Num).
const char* kApp =
    "module App; "
    "import Dep; "
    "class D: G2<Num> "
    "  public constructor() "
    "  end constructor; "
    "  public override method Y<S>(a: S): int where S: IBox<Num> => 5; "
    "end D; "
    "class P "
    "  public static method Main(): int "
    "    var d := new D(); "
    "    Console.WriteLine(d.Y(new Num())); "
    "    return 0; "
    "  end Main; "
    "end P; ";

}  // namespace

// ---------------------------------------------------------------------------
// R1 — ★ THE CROSS-MODULE TWIN of the issue's one-module repro. The
// importer's restatement is the inherited set read in the importer's scope,
// so §14.2 admits it and the program must compile and print 5.
//
// Pre-fix (r30-c1): REJECTED — "override of `Y` restates a `where S: ...`
// clause that differs from the inherited constraint set — omit the clause to
// inherit it exactly, or restate the identical set (§14.2)".
// ---------------------------------------------------------------------------
BEZEL_TEST(xmod_override_where_restated_inherited_set_10495,
           importer_restating_the_inherited_where_clause_is_admitted) {
    JitResult r = runAotModules({ModuleSource{"Dep", kLib},
                                  ModuleSource{"App", kApp}},
                                 "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
}

// The §14.2 POSITIONAL rename across the module boundary: the library
// declares a method with TWO type parameters of its own whose bound names
// the second one, and the importer's override renames (or swaps) them.
//
// §14.2: "The two declarations' method-level type parameters, equal in
// number, correspond by position (§11.2's *Generic members*), and the
// inherited set is read under the implemented interface's or overridden
// base's substitution, ITS METHOD TYPE PARAMETERS RENAMED POSITIONALLY".
//
// The library's `M<S, R>` carries `where S: IBox<R>`; `R` is the method's OWN
// second type parameter, so the inherited set's spelling under the importer's
// names depends on the rename of BOTH — and the imported set rides the module
// side table (the loader's reconstruction carries no `where` clause, #8678).
const char* kLibTwoParams =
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
    "  public virtual method M<S, R>(a: S, b: R): int where S: IBox<R> => 1; "
    "end G; ";

// The importer renames the parameter the bound NAMES (`R` -> `B`) and
// restates the clause under the new name — the cross-module twin of R5 in
// tests/sema/override_where_restated_inherited_set_10495_test.cpp.
const char* kAppRename =
    "module App; "
    "import Dep; "
    "class D: G<Num> "
    "  public constructor() "
    "  end constructor; "
    "  public override method M<S, B>(a: S, b: B): int where S: IBox<B> => 2; "
    "end D; "
    "class P "
    "  public static method Main(): int "
    "    var d := new D(); "
    "    Console.WriteLine(d.M(new Num(), new Num())); "
    "    return 0; "
    "  end Main; "
    "end P; ";

// The importer SWAPS its two type parameters (`M<R, S>`) and restates
// `where R: IBox<S>` — the cross-module twin of R6.
const char* kAppSwap =
    "module App; "
    "import Dep; "
    "class D: G<Num> "
    "  public constructor() "
    "  end constructor; "
    "  public override method M<R, S>(a: R, b: S): int where R: IBox<S> => 2; "
    "end D; "
    "class P "
    "  public static method Main(): int "
    "    var d := new D(); "
    "    Console.WriteLine(d.M(new Num(), new Num())); "
    "    return 0; "
    "  end Main; "
    "end P; ";

// ---------------------------------------------------------------------------
// R2 — the imported twin of R5: the importer renames the method type
// parameter the inherited BOUND names and restates the clause under the new
// name. The inherited set (the library's `where S: IBox<R>`, read under the
// importer's substitution) is `where S: IBox<B>` — the set the importer
// writes.
//
// Pre-fix (the cherry-picked 5ac8d3296): REJECTED — the rename covered only
// the parameter that CARRIES the clause.
// ---------------------------------------------------------------------------
BEZEL_TEST(xmod_override_where_restated_inherited_set_10495,
           importer_restatement_renaming_the_referenced_method_type_parameter_is_admitted) {
    JitResult r = runAotModules({ModuleSource{"Dep", kLibTwoParams},
                                  ModuleSource{"App", kAppRename}},
                                 "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2\n"));
}

// ---------------------------------------------------------------------------
// R3 — the imported twin of R6: the importer SWAPS its two method type
// parameters and restates the clause under the swapped names. §14.2's
// positional rename is a SIMULTANEOUS substitution of the whole list, so the
// swap is a legal restatement.
//
// Pre-fix (the cherry-picked 5ac8d3296): REJECTED.
// ---------------------------------------------------------------------------
BEZEL_TEST(xmod_override_where_restated_inherited_set_10495,
           importer_positional_swap_of_the_method_type_parameters_is_admitted) {
    JitResult r = runAotModules({ModuleSource{"Dep", kLibTwoParams},
                                  ModuleSource{"App", kAppSwap}},
                                 "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2\n"));
}
