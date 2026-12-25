// fix #11443 (§30.5, §2.8.2, v0.377): awaiting an IMPORTED `OwningTask<T>`
// outside an owned-consuming context is REFUSED — exactly as the same await in
// the declaring module is.
//
// THE RULE. §30.5's Pattern B row (spec v0.377), verbatim:
//
//   "`OwningTask<T>` for class or interface T (Pattern B) (derives: K1 + K3 —
//   the await mints an owned result, which must reach a discharging position):
//   the await must appear in an owned-consuming context — the consume table's
//   positions (Appendix F.1), not re-listed here."
//
// and §30.5's Pattern-B-specific instances name the consuming positions: "the
// owned binding forms are `using var x := await ...` (the canonical form;
// `await using var x := await ...` for an asynchronously-disposable result) and
// `var x := await ...` … and the discard statement `_ := await ...;`".
//
// The rule is a property of the AWAITED TYPE, not of the module the type came
// from: §2.8.2 (v0.377) — "an imported class has the rules of a local one, so
// the two modules must agree".
//
// THE DEFECT. The ONE classifier that reads an awaited operand's task kind
// (`MethodOwnership::awaitTaskKind`) read the head off the operand type's
// SYNTACTIC node and declined when there was none. An IMPORTED type has no
// syntactic node — the built-in's head travels in the module's metadata by
// NAME (§2.8.3 rule 3) — so every imported task type was classified
// "not a task", and §30.5's Pattern B check never ran: the imported
// `OwningTask<T>` was awaited as a bare statement, dropping the
// ownership-transferring result without disposal, while the SAME program with
// the type declared in the awaiting module was refused.
//
// THE SAME READ, IN THE EMITTER. The emitter's own task-head read
// (`LlvmBackend_Async.cpp`'s `isOwnedTask` / `isPlainTask`) had the same
// syntactic-node requirement, and the two consequences of it were both wrong
// for an imported task:
//
//   * the await did NOT clear the task's result slot, so the task's own
//     result disposer disposed the value the await had already transferred
//     to its binding: a DOUBLE DISPOSE. MEASURED on the base: `using var c
//     := await b.Value;` over an imported `OwningTask<C>` SEGFAULTED (exit
//     139; AddressSanitizer: "SEGV … in bz$elemDispose … bz_task_destroy");
//   * the task was not marked spent after its first await, so §30.5's
//     single-consumer rule ("a second await raises
//     `InvalidOperationException`") did not reach the imported spelling.
//
// MEASURED on the base (r49-batch49p @ 73022ecbf, build/bezelc, AOT): every
// program below COMPILED CLEAN and ran (exit 0; only the §21.9 unused-result
// warning), while the same-module spelling was correctly refused with
//
//   awaiting an `OwningTask<T>` (Pattern B) must appear in an owned-consuming
//   context — a `using var`/`var` binding, an explicit `_ := ...` discard
//   (§17.13), an `owned` argument, an owned-field/owned-slot assignment, or an
//   owned `return` — otherwise the ownership-transferring result is dropped
//   without disposal (§30.5; the canonical form is `using var x := await ...`)
//
// THE ROWS. Five shapes of the same rule, all RED on the base: the PROPERTY
// read (the issue's own repro), the METHOD result, the FIELD read, a GENERIC
// HOLDER, and the same await through THREE modules (the type declared in the
// first, the holder in the second, the await in the third). A sixth row is
// the CONSUMING position the base BROKE — the `using var` binding, which the
// base admitted and then crashed in.
//
// The consuming positions of §30.5 / Appendix F.1 — `var x := await ...`,
// `_ := await ...`, an `owned` argument, an owned-field assignment and an
// owned `return` — stay ACCEPTED for the imported spelling too. They are
// GREEN on the base, so they are NOT gtest rows: they live in the producer's
// probe directory under `corpus-candidates/`.
//
// ORACLE. `runAotModulesChecked` — the checked multi-module AOT path with the
// AddressSanitizer pass over the GENERATED code and LeakSanitizer at exit.

#include <string>
#include <utility>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::notRefusedModules;
using bezel::test::runAotModulesChecked;

namespace {

// The §30.5 Pattern B refusal's own wording — the sentence the same-module
// spelling draws on the base.
constexpr char kPatternB[] =
    "awaiting an `OwningTask<T>` (Pattern B) must appear in an owned-consuming "
    "context";

// The library: the class whose result type is Pattern B, and the shapes the
// await can reach it through.
const std::string kLibrary =
    "module Lib; "
    "import System; "
    "import System.Collections.Generic; "
    "import System.Threading.Tasks; "
    "public class C "
    "  public N: int := 1; "
    "end C; "
    "public class Bx "
    "  private owned _t: OwningTask<C> := Task.FromOwnedResult<C>(new C()); "
    "  public property Value: OwningTask<C> => this._t; "
    "  public owned Field: OwningTask<C> := "
    "Task.FromOwnedResult<C>(new C()); "
    "  public static method Make(): OwningTask<C> "
    "    return Task.FromOwnedResult<C>(new C()); "
    "  end Make; "
    "end Bx; "
    "public class Holder<T> where T: class "
    "  private owned _t: OwningTask<T>; "
    "  public property Value: OwningTask<T> => this._t; "
    "  public constructor(owned t: OwningTask<T>) _t := t; end constructor; "
    "end Holder; ";

// The middle module of the three-module shape: it declares the holder and
// imports the type.
const std::string kMiddle =
    "module Mid; "
    "import Lib; "
    "import System; "
    "import System.Collections.Generic; "
    "import System.Threading.Tasks; "
    "public class Mid2 "
    "  private owned _t: OwningTask<C> := Task.FromOwnedResult<C>(new C()); "
    "  public property Value: OwningTask<C> => this._t; "
    "end Mid2; ";

// The app module, with `body` in Main.
std::string app(const std::string& body) {
    return "module App; "
           "import Lib; "
           "import System; "
           "import System.Collections.Generic; "
           "import System.Threading.Tasks; "
           "public class Program "
           "  public static async method Main(): Task<int> "
           "    using var b := new Bx(); " +
           body +
           "    return 0; "
           "  end Main; "
           "end Program; ";
}

}  // namespace

// THE ISSUE'S OWN REPRO — the PROPERTY read of an imported `OwningTask<C>`,
// awaited as a bare statement.
BEZEL_TEST(imported_owning_task_await_11443,
           an_imported_owning_task_property_await_outside_a_consuming_context_is_refused) {
    BEZEL_EXPECT_EQ(
        notRefusedModules(
            {ModuleSource{"Lib", kLibrary},
             ModuleSource{"App", app("    await b.Value; ")}},
            "App", kPatternB),
        "");
}

// The METHOD RESULT of an imported `OwningTask<C>` — the same rule at the
// other shape of the awaited operand.
BEZEL_TEST(imported_owning_task_await_11443,
           an_imported_owning_task_method_result_await_outside_a_consuming_context_is_refused) {
    BEZEL_EXPECT_EQ(
        notRefusedModules(
            {ModuleSource{"Lib", kLibrary},
             ModuleSource{"App", app("    await Bx.Make(); ")}},
            "App", kPatternB),
        "");
}

// The FIELD read of an imported `OwningTask<C>`.
BEZEL_TEST(imported_owning_task_await_11443,
           an_imported_owning_task_field_await_outside_a_consuming_context_is_refused) {
    BEZEL_EXPECT_EQ(
        notRefusedModules(
            {ModuleSource{"Lib", kLibrary},
             ModuleSource{"App", app("    await b.Field; ")}},
            "App", kPatternB),
        "");
}

// A GENERIC HOLDER: the awaited type is `OwningTask<T>` over a type
// parameter, instantiated at a class type.
BEZEL_TEST(imported_owning_task_await_11443,
           an_imported_owning_task_generic_holder_await_outside_a_consuming_context_is_refused) {
    BEZEL_EXPECT_EQ(
        notRefusedModules(
            {ModuleSource{"Lib", kLibrary},
             ModuleSource{"App",
                          "module App; "
                          "import Lib; "
                          "import System; "
                          "import System.Collections.Generic; "
                          "import System.Threading.Tasks; "
                          "public class Program "
                          "  public static async method Main(): Task<int> "
                          "    using var h := new Holder<C>("
                          "Task.FromOwnedResult<C>(new C())); "
                          "    await h.Value; "
                          "    return 0; "
                          "  end Main; "
                          "end Program; "}},
            "App", kPatternB),
        "");
}

// THREE modules: the type is declared in the first, the holder in the
// second, and the await in the third.
BEZEL_TEST(imported_owning_task_await_11443,
           an_imported_owning_task_await_through_three_modules_is_refused) {
    BEZEL_EXPECT_EQ(
        notRefusedModules(
            {ModuleSource{"Lib", kLibrary},
             ModuleSource{"Mid", kMiddle},
             ModuleSource{"App",
                          "module App; "
                          "import Mid; "
                          "import System; "
                          "import System.Collections.Generic; "
                          "import System.Threading.Tasks; "
                          "public class Program "
                          "  public static async method Main(): Task<int> "
                          "    using var m := new Mid2(); "
                          "    await m.Value; "
                          "    return 0; "
                          "  end Main; "
                          "end Program; "}},
            "App", kPatternB),
        "");
}

// The refusal is the §30.5 Pattern B diagnostic itself — the same sentence
// the declaring-module spelling draws — and it cites §30.5.
BEZEL_TEST(imported_owning_task_await_11443,
           the_imported_owning_task_refusal_is_the_section_30_5_pattern_b_diagnostic) {
    const JitResult r = runAotModulesChecked(
        {ModuleSource{"Lib", kLibrary}, ModuleSource{"App", app("    await b.Value; ")}},
        "App");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kPatternB));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "\xC2\xA7""30.5"));
}

// THE CONSUMING POSITION THE BASE BROKE. §30.5's Pattern-B-owned binding
// form — `using var x := await ...` — is the canonical form, and over an
// IMPORTED `OwningTask<C>` it did not merely admit the program: it CRASHED.
//
// MEASURED on the base (r49-batch49p @ 73022ecbf, build/bezelc, AOT): the
// program compiled clean and the process DIED with SIGSEGV (exit 139) —
// AddressSanitizer: "SEGV on unknown address 0x000000000026 … in
// bz$elemDispose … bz_task_destroy … bz_task_release … bz_task_free …
// bz_task_faf_settle … bz$Lib.Bx$DisposeCore". The awaited value was
// disposed TWICE: the await transferred it to the binding, and the task's
// own result disposer disposed it again when the task was destroyed — the
// task's result slot was never cleared, because the emitter's task-head read
// (§30.5's Pattern B) did not recognise the IMPORTED `OwningTask<T>`.
//
// The SAME program with the type declared in the AWAITING module ran clean
// (exit 0), so the difference is the module the type came from — §2.8.2:
// "an imported class has the rules of a local one".
BEZEL_TEST(imported_owning_task_await_11443,
           an_imported_owning_task_await_in_a_using_var_binding_runs) {
    const JitResult r = runAotModulesChecked(
        {ModuleSource{"Lib", kLibrary},
         ModuleSource{"App", app("    using var c := await b.Value;\n"
                                 "    Console.WriteLine(c.N);\n")}},
        "App");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}
