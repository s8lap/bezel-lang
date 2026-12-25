// fix #11467 (§2.3 / §2.7 rule 2 / §30.3 / §2.8.2, v0.377): an IMPORTED user
// class named `Task` / `Task<T>` / `OwningTask<T>` is an ORDINARY type — the
// built-in runtime task is not taken for it.
//
// THE RULE. §2.3 (v0.377) *Always-available names* lists the task family —
// "`Task`, `Task<T>`, `OwningTask<T>`" — in the **Shadowable?** column as
// **Yes**, and the paragraph under the table says: "every other
// always-available name may be shadowed by local declarations under the
// normal name-resolution rules, and stands in those rules where an imported
// bare name does (§2.7 rule 1)". §2.7 (v0.377) rule 2: "match the longest
// dotted prefix of the chain against an imported module's full name (or the
// current module's). The remainder then resolves against that module's public
// declarations, continuing as in rule 1." §3.4 (v0.377) adds: "This does not
// reserve other standard-library type names — only the PascalCase aliases of
// the primitive value types and `String`; an ordinary library type such as
// `Array` or `Stream` may still be shadowed by a user type under the normal
// name-resolution rules."
//
// So `Lib.Task<T>` names the USER class in `Lib`, and `k.Result` is that
// class's own property.
//
// §2.8.2 (v0.377) is the rule that makes the two modules agree: "an imported
// class has the rules of a local one, so the two modules must agree".
//
// THE DEFECT. The compiler told the built-in task from a user type by asking
// "does this type's declaration carry a user `ast::TypeDecl`?" — the
// pre-#2997 test. That is TRUE for a built-in (a `builtinClassSym` has no
// `decl`) and FALSE for a USER class declared in the SAME module (it has
// one) — but it is ALSO false for an IMPORTED user class, because
// ModuleLoader never assigns `Symbol::decl` for a type across the module
// boundary (#3141). So `Lib.Task<T>` was taken for the runtime task:
//
//   * the `Result` read was lowered as the built-in's blocking result read
//     (`bz_task_take_result` on a frame that was never a task), so the
//     program HUNG — it never reached its `WriteLine` and never exited;
//   * the scope-end disposal freed the user class instance as a task frame.
//
// MEASURED on the base (r49-m109-11467 @ d6a1036dd, build/bezelc, AOT): every
// program below HUNG (the harness's 30 s run deadline fired) or CRASHED,
// while the same program with the class declared in the USING module was
// correct — the module boundary is what turned it on.
//
// THE CURE. One predicate, shared by sema and codegen
// (`sema::builtinTaskFamilyHeadName`, src/sema/BuiltinTaskFamily.hpp): the
// house discriminator `isUserDeclaredTypeSym` (#5272) tells a user type from
// a built-in — a built-in's `TypeSymbol` has no `ast::TypeDecl` AND no
// originating module, so an IMPORTED user class (no `decl`, but a populated
// `moduleName`) is told apart from the built-in.
//
// ORACLE. `runAotModulesChecked` — the checked multi-module AOT path, with
// the AddressSanitizer pass over the GENERATED code and LeakSanitizer at
// exit. The base's hang is a TIMEOUT in this oracle, so every row is RED
// there (the harness kills the runaway child and reports the deadline), and
// GREEN here.

#include <string>
#include <utility>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

namespace {

// The library: a USER class named `Task` (generic), one named `Task` (plain),
// one named `OwningTask<T>`, and a user RECORD named `Task` — the four
// declarations the §2.3 Task-family row makes shadowable.
const std::string kLibrary =
    "module Lib; "
    "import System; "
    "public class Task<T> "
    "  public property Result: T => _r; "
    "  public property Value: T => _r; "
    "  public property Status: int => 1; "
    "  public property IsCompleted: bool => true; "
    "  public method Wait(): int => 7; "
    "  private _r: T; "
    "  public constructor(r: T) _r := r; end constructor; "
    "end Task; "
    "public class PlainTask "
    "  public property Value: int => _v; "
    "  private _v: int; "
    "  public constructor(v: int) _v := v; end constructor; "
    "end PlainTask; "
    "public class OwningTask<T> "
    "  public property Value: T => _r; "
    "  private _r: T; "
    "  public constructor(r: T) _r := r; end constructor; "
    "end OwningTask; ";

// The library of the RECORD row: a user record named `Task` — the same
// shadowable spelling, in a shape whose layout is not a task frame's.
const std::string kRecordLibrary =
    "module Rec; "
    "import System; "
    "public record Task "
    "  public V: int; "
    "  public constructor(v: int) V := v; end constructor; "
    "end Task; ";

// The app module, with `body` in Main. `extra` is any declaration that must
// sit before the entry class.
std::string app(const std::string& body, const std::string& extra = "") {
    return "module App; "
           "import Lib; "
           "import System; " +
           extra +
           "public class Program "
           "  public static method Main(): int "
           + body +
           "    return 0; "
           "  end Main; "
           "end Program; ";
}

JitResult run(const std::vector<ModuleSource>& mods, const char* entry) {
    return runAotModulesChecked(mods, entry);
}

// The row body: the program must RUN, exit 0 and print `out`.
void expectRun(const std::vector<ModuleSource>& mods, const char* entry,
               const std::string& out) {
    const JitResult r = run(mods, entry);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// THE ISSUE'S OWN REPRO — the imported generic `Task<T>`'s `Result` read.
// §2.3: the task family is SHADOWABLE, so `Lib.Task<int>` is the USER class
// and `k.Result` is that class's own property.
BEZEL_TEST(imported_user_task_shadow_11467,
           an_imported_user_task_result_read_is_the_user_property_spec_2_3) {
    expectRun({ModuleSource{"Lib", kLibrary},
               ModuleSource{"App", app(
                   "    using var k := new Lib.Task<int>(7);\n"
                   "    Console.WriteLine($\"r={k.Result}\");\n")}},
              "App", "r=7\n");
}

// The same class with a member NOT named `Result` — the read is the USER's
// property either way.
BEZEL_TEST(imported_user_task_shadow_11467,
           an_imported_user_task_value_read_is_the_user_property_spec_2_3) {
    expectRun({ModuleSource{"Lib", kLibrary},
               ModuleSource{"App", app(
                   "    using var k := new Lib.Task<int>(7);\n"
                   "    Console.WriteLine($\"v={k.Value}\");\n")}},
              "App", "v=7\n");
}

// The user's OWN members, whose names are the built-in task's member names
// (`Result`, `Value`, `Status`, `IsCompleted`, `Wait`) — §2.3's shadowing
// reaches the member names too, because the RECEIVER is the user's class.
BEZEL_TEST(imported_user_task_shadow_11467,
           an_imported_user_task_members_are_the_user_members_spec_2_3) {
    expectRun({ModuleSource{"Lib", kLibrary},
               ModuleSource{"App", app(
                   "    using var k := new Lib.Task<int>(7);\n"
                   "    Console.WriteLine($\"r={k.Result} s={k.Status} "
                   "c={k.IsCompleted} w={k.Wait()}\");\n")}},
              "App", "r=7 s=1 c=True w=7\n");
}

// The `OwningTask<T>` half of the family — §2.3's own spelling.
BEZEL_TEST(imported_user_task_shadow_11467,
           an_imported_user_owning_task_read_is_the_user_property_spec_2_3) {
    expectRun({ModuleSource{"Lib", kLibrary},
               ModuleSource{"App", app(
                   "    using var k := new Lib.OwningTask<int>(7);\n"
                   "    Console.WriteLine($\"v={k.Value}\");\n")}},
              "App", "v=7\n");
}

// A user RECORD named `Task` — the base CRASHED here (SIGSEGV after the
// read), because the record's layout is not a task frame's. The record lives
// in its own module: one module cannot export two public types of the same
// name (the class `Task` and the record `Task` would collide), and §2.8.2
// asks the two modules to agree.
BEZEL_TEST(imported_user_task_shadow_11467,
           an_imported_user_task_record_read_is_the_user_component_spec_2_3) {
    expectRun({ModuleSource{"Rec", kRecordLibrary},
               ModuleSource{"App",
                            "module App; "
                            "import Rec; "
                            "import System; "
                            "public class Program "
                            "  public static method Main(): int "
                            "    using var k := new Rec.Task(7); "
                            "    Console.WriteLine($\"v={k.V}\"); "
                            "    return 0; "
                            "  end Main; "
                            "end Program; "}},
              "App", "v=7\n");
}

// A TYPE ALIAS over the imported user class (§27.8, #1462): an alias resolves
// TRANSPARENTLY, so the alias stands for the very same user class — the
// alias's own head (`MyTask`) is not the built-in's either.
BEZEL_TEST(imported_user_task_shadow_11467,
           an_imported_user_task_through_a_type_alias_is_the_user_class_spec_27_8) {
    expectRun({ModuleSource{"Lib", kLibrary},
               ModuleSource{"App",
                            "module App; "
                            "import Lib; "
                            "import System; "
                            "type MyTask := Lib.Task<int>; "
                            "public class Program "
                            "  public static method Main(): int "
                            "    using var k := new MyTask(7); "
                            "    Console.WriteLine($\"r={k.Result}\"); "
                            "    return 0; "
                            "  end Main; "
                            "end Program; "}},
              "App", "r=7\n");
}

// The imported class as a PARAMETER type — the same rule at the other
// position a type reference reaches.
BEZEL_TEST(imported_user_task_shadow_11467,
           an_imported_user_task_parameter_type_is_the_user_class_spec_2_3) {
    expectRun({ModuleSource{"Lib", kLibrary},
               ModuleSource{"App", app(
                   "    using var k := new Lib.Task<int>(7);\n"
                   "    Console.WriteLine($\"r={Helper.Take(k)}\");\n",
                   "public class Helper "
                   "  public static method Take(k: Lib.Task<int>): int => k.Result; "
                   "end Helper; ")}},
              "App", "r=7\n");
}

// The imported class as a FIELD type.
BEZEL_TEST(imported_user_task_shadow_11467,
           an_imported_user_task_field_type_is_the_user_class_spec_2_3) {
    expectRun({ModuleSource{"Lib", kLibrary},
               ModuleSource{"App",
                            "module App; "
                            "import Lib; "
                            "import System; "
                            "public class Holder "
                            "  public owned Tsk: Lib.Task<int>; "
                            "  public constructor() Tsk := new Lib.Task<int>(7); "
                            "end constructor; "
                            "end Holder; "
                            "public class Program "
                            "  public static method Main(): int "
                            "    using var h := new Holder(); "
                            "    Console.WriteLine($\"r={h.Tsk.Result}\"); "
                            "    return 0; "
                            "  end Main; "
                            "end Program; "}},
              "App", "r=7\n");
}

// The imported class reached through an IMPORT ALIAS (§2.2): the alias names
// the same module, so the same rule applies.
BEZEL_TEST(imported_user_task_shadow_11467,
           an_imported_user_task_through_an_import_alias_is_the_user_class_spec_2_3) {
    expectRun({ModuleSource{"Lib", kLibrary},
               ModuleSource{"App",
                            "module App; "
                            "import Lib as M; "
                            "import System; "
                            "public class Program "
                            "  public static method Main(): int "
                            "    using var k := new M.Task<int>(7); "
                            "    Console.WriteLine($\"r={k.Result}\"); "
                            "    return 0; "
                            "  end Main; "
                            "end Program; "}},
              "App", "r=7\n");
}

// THE LOOPED ROW. The base's disposal freed a user class instance as a task
// frame, so a run that creates and disposes many of them is where a leak or
// a double free would show; the loop amplifies it (200 iterations).
BEZEL_TEST(imported_user_task_shadow_11467,
           an_imported_user_task_created_and_disposed_200_times_leaks_nothing_spec_2_8_2) {
    expectRun({ModuleSource{"Lib", kLibrary},
               ModuleSource{"App", app(
                   "    var s := 0;\n"
                   "    var i := 0;\n"
                   "    while i < 200 do\n"
                   "      using var k := new Lib.Task<int>(i);\n"
                   "      s := s + k.Result;\n"
                   "      i := i + 1;\n"
                   "    end;\n"
                   "    Console.WriteLine($\"s={s}\");\n")}},
              "App", "s=19900\n");
}

// THE REAL TASK IN THE SAME PROGRAM. The built-in `Task` is reached by its
// module's qualified name (§2.3: "the always-available one by its module's
// qualified name (`System.Threading.Task` under `import System.Threading;`)"),
// so the USER's `Lib.Task` and the BUILT-IN's `Task` are both in scope, and
// the built-in must keep behaving as the built-in.
BEZEL_TEST(imported_user_task_shadow_11467,
           the_real_task_is_unchanged_beside_an_imported_user_task_spec_30_3) {
    expectRun({ModuleSource{"Lib", kLibrary},
               ModuleSource{"App",
                            "module App; "
                            "import Lib; "
                            "import System; "
                            "import System.Threading; "
                            "public class Program "
                            "  public static method Main(): int "
                            "    using var k := new Lib.Task<int>(7); "
                            "    using var t := System.Threading.Task.FromResult(5); "
                            "    Console.WriteLine($\"r={k.Result} q={t.Result}\"); "
                            "    return 0; "
                            "  end Main; "
                            "end Program; "}},
              "App", "r=7 q=5\n");
}
