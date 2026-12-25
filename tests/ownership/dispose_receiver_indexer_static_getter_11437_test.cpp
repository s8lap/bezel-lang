// fix #11437 (§37.3, §36.4, §36.5, v0.377): `Dispose()` on an INDEXER
// getter's result and on a STATIC property getter's result is refused.
//
// THE RULE. §37.3 *Who may call `Dispose()`* (spec v0.377), verbatim:
//
//   "`Dispose()` or a direct `DisposeAsync()` call through a borrow is a
//   compile error. The borrow receivers: a borrowed local or parameter —
//   including `this` … — a non-`owned` field read, an owned-field read
//   outside the declaring class, a `static owned` field read (a borrow of
//   [K2]'s always-live source, which only §22.13's exit pass disposes —
//   [K9.4]), **a getter or other non-`owned` call result** (a `Task`-family
//   call result is an owned temporary — §36.4 — and is not in this list),
//   …"
//
// and §37.3's A4 bullet:
//
//   "A getter is a borrow-producing position — properties and indexers do not
//   carry `owned` (§23); the `owned` modifier applies only to fields — so its
//   return is always a borrow … This holds at every declared type, a
//   mint-announcing one included … and **a property or indexer read lends at
//   every type**."
//
// §36.4's producers table carries the two storage rows the two shapes below
// read: "Indexer access `coll[i]` | Borrowed (qualified by family, reconciling
// §41.1)" and "Static property access `T.P` (class-typed result) | Borrowed
// (source: the declaring type's static storage)". §36.5's *Not calls* rule
// adds the mint-announcing half: "a read of storage of a mint-announcing type
// lends a borrow of the storage".
//
// THE DEFECT. The check that reads a getter's borrow-ness
// (`MethodOwnership::propertyReadIsRecognizedBorrow`) reached only the
// INSTANCE property spelling, and its indexer arm answered "false" on a
// ground that is no longer true (the indexer's resolved PropertySymbol IS
// attached to the IndexExpr, so the arm does see one). The two shapes below
// therefore reached the disposal call as if their results were owned values.
//
// MEASURED on the base (r49-batch49p @ 73022ecbf, build/bezelc, AOT):
//
//   * `b[0].Dispose()` over a user indexer — COMPILED CLEAN and disposed the
//     receiver's own `owned` field; the receiver's `using var` teardown then
//     disposed it a second time (the process aborted, exit 134);
//   * `Bx.Value.Dispose()` over a `static` `Task`-family property — COMPILED
//     CLEAN, ran, exit 0, and disposed the shared static's task from outside
//     its holder (§22.13's exit pass is that task's only disposer);
//   * `b[0].Dispose()` over an IMPORTED indexer — COMPILED CLEAN, ran,
//     exit 0 (the import has no body to scan, so the read was admitted);
//   * `b[0].Dispose()` over an indexer whose result type is a TYPE
//     PARAMETER — COMPILED CLEAN and the program then HUNG (the run timed
//     out at 60 s).
//
// THE NEIGHBOURS, all measured on the base and all unchanged by this fix:
//
//   * the INSTANCE-property twin of the same read — already refused;
//   * an INTERFACE indexer (`v[0].Dispose()` over an `IFace`-typed
//     receiver) — already refused;
//   * the null-conditional spelling over an indexer result
//     (`b[0]?.Dispose()`) — already refused. There is no null-conditional
//     INDEX spelling in the language (`?.` is a member access and `?(…)` a
//     call — §7.5 / §7.6), so `b?[0]` does not parse;
//   * the BUILT-IN COLLECTIONS' verdict — unchanged: `o[0].Dispose()` over an
//     `OwningArray<C>` draws "cannot call `Dispose()` on an owning-collection
//     element read (§28.6 …)" and `a[0].Dispose()` over an `Array<string>`
//     draws "cannot call `Dispose()` on an element borrow read from a
//     borrowing-family collection (§28.6 …)" — the built-in families have
//     their own §41.1 rules and this fix does not touch them;
//   * an `owned` RETURN stays allowed: `Bx.Make().Dispose()` over a method
//     declared `owned Task` compiles clean and runs.
//
// The neighbours are GREEN on the base, so they are NOT gtest rows (a program
// that is green on the base pins nothing): they are the producer's corpus
// candidates (`corpus-candidates/`).
//
// All rows are on the CHECKED oracle (`runAotChecked`): the program is
// rejected at compile time, so the sanitizer leg never runs, but the oracle
// that CARRIES the rejection is the checked one (lane contract §5).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotChecked;
using bezel::test::runAotModulesChecked;

namespace {

// The §37.3 getter-result receiver diagnostic — the compiler's own wording.
constexpr char kGetterResult[] = "cannot call `Dispose()` on a getter result";

// The holder whose INDEXER getter lends the receiver's own `owned` field.
constexpr char kIndexerProgram[] =
    "module M;\n"
    "import System;\n"
    "import System.Threading.Tasks;\n"
    "public class Bx\n"
    "  private owned _t: Task := Task.FromCancelled();\n"
    "  public property [i: int]: Task => this._t;\n"
    "end Bx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var b := new Bx();\n"
    "    b[0].Dispose();\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same holder with a STATIC `Task`-family property over a `static owned`
// field — the read is a borrow of the declaring type's static storage
// (§36.4), and §22.13's exit pass is that task's only disposer (§37.3).
constexpr char kStaticPropertyProgram[] =
    "module M;\n"
    "import System;\n"
    "import System.Threading.Tasks;\n"
    "public class Bx\n"
    "  private static owned readonly _t: Task := Task.FromCancelled();\n"
    "  public static property Value: Task => Bx._t;\n"
    "end Bx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Bx.Value.Dispose();\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The refusal: one error, at the disposal call, with the compiler's own
// §37.3 getter-result wording.
void expectGetterResultRefused(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kGetterResult));
}

// The IMPORTED indexer — §2.8.2: an imported class has the rules of a local
// one, so the two modules must agree. The import has no accessor BODY to
// scan, so the read was admitted on the base.
constexpr char kImportedLibrary[] =
    "module Lib;\n"
    "import System;\n"
    "import System.Threading.Tasks;\n"
    "public class Bx\n"
    "  private owned _t: Task := Task.FromCancelled();\n"
    "  public property [i: int]: Task => this._t;\n"
    "end Bx;\n";

constexpr char kImportedApp[] =
    "module App;\n"
    "import Lib;\n"
    "import System;\n"
    "import System.Threading.Tasks;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var b := new Bx();\n"
    "    b[0].Dispose();\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The indexer whose result type is a TYPE PARAMETER — the read lends at
// every type (§37.3's A4 bullet), so the parameter's own bound does not
// decide it.
constexpr char kTypeParameterIndexerProgram[] =
    "module M;\n"
    "import System;\n"
    "import System.Threading.Tasks;\n"
    "public class Box<T>\n"
    "  private owned _t: Task := Task.FromCancelled();\n"
    "  public property [i: int]: T => this._t;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var b := new Box<Task>();\n"
    "    b[0].Dispose();\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// THE ISSUE'S REPRO — the INDEXER getter's result is a borrow of the
// receiver's field, so the caller does not own it (§37.3, §36.4).
BEZEL_TEST(dispose_receiver_indexer_static_getter_11437,
           an_indexer_getter_result_may_not_be_disposed) {
    expectGetterResultRefused(runAotChecked(kIndexerProgram));
}

// The STATIC property getter's result is a borrow of the declaring type's
// static storage, whose only disposer is §22.13's exit pass (§37.3, §36.4).
BEZEL_TEST(dispose_receiver_indexer_static_getter_11437,
           a_static_property_getter_result_may_not_be_disposed) {
    expectGetterResultRefused(runAotChecked(kStaticPropertyProgram));
}

// The IMPORTED indexer — §2.8.2: an imported class has the rules of a local
// one, so the two modules must agree.
BEZEL_TEST(dispose_receiver_indexer_static_getter_11437,
           an_imported_indexer_getter_result_may_not_be_disposed) {
    expectGetterResultRefused(runAotModulesChecked(
        {ModuleSource{"Lib", kImportedLibrary},
         ModuleSource{"App", kImportedApp}},
        "App"));
}

// The indexer whose result type is a TYPE PARAMETER — a property or indexer
// read lends at every type (§37.3's A4 bullet).
BEZEL_TEST(dispose_receiver_indexer_static_getter_11437,
           a_type_parameter_indexer_getter_result_may_not_be_disposed) {
    expectGetterResultRefused(runAotChecked(kTypeParameterIndexerProgram));
}
