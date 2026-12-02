// fix #10137 (stdlib §6.8 / spec §30.14, v0.361): `Domain.Spawn`'s plain
// argument row and plain result row admitted a BUILT-IN class.
//
// stdlib §6.8 (v0.361), verbatim: "a plain `arg: A` row and a plain `R`
// result row admit no class type other than `string` and `Type`. At those
// positions a `notnull` argument is a sendable value type, `string` or
// `Type` — spec §30.5's non-class category — and an instantiation at any
// other class type ... is a **compile error at the call site** naming the
// `owned` row as the remedy: a class instance crosses a domain only as an
// owned transfer (spec §30.14), and the plain row would carry a borrow of an
// object the origin domain keeps using. A `Shared<T>` handle is a class and
// takes the `owned` row too — clone, then move the clone."
//
// THE DEFECT. The call-site check read the entry parameter's `TypeSymbol`
// (`paramTy->declaration->kind == Class`), which a built-in class does not
// carry in a type position (#1463), and the result row had no class check at
// all (a USER class plain static return is refused at its declaration by
// §28.3's static-return rule, which does not see a built-in either). So
// `Shared<Mutex>`, `Array<int>` and `Mutex` crossed the boundary on a plain
// row as a borrow, and the clone / the result leaked.
//
// ORACLE. `runAot`. The rejection rows assert the §6.8 diagnostic BY TEXT,
// exactly once, at a real location, so a rejection for an unrelated reason
// cannot pass. The control RUNS its program 200x and asserts stdout.
//
// ROWS.
//   R1 (RED on the base) — the issue's own repro: `Run(s: Shared<Mutex>)`,
//      a PLAIN row, passed `s.Clone()`.
//   R2 (RED on the base) — `Run(a: Array<int>)`, a PLAIN row: a built-in
//      collection class (sendable by element) passed by borrow.
//   R3 (RED on the base) — `Run(n: int): Mutex`, a PLAIN `R` result row.
//   C1 (BASE-GREEN boundary control) — the `owned` row
//      `Run(owned s: Shared<Mutex>)`, passed `s.Clone()`, 200x: still
//      admitted and runs clean. RED under the WRONG fix that refuses every
//      built-in class argument whatever the entry parameter's modifier.
//
// Authority: stdlib §6.8, spec §30.14, §28.13 (v0.361).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

const char* kSharedMutexPlainArg =
    "module M;\n"
    "import System;\n"
    "import System.Threading;\n"
    "public class Worker\n"
    "  public static method Run(s: Shared<Mutex>): int\n"
    "    return 1;\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var m := new Mutex();\n"
    "    using var s := new Shared<Mutex>(move m);\n"
    "    using var t := Domain.Spawn(Worker.Run, s.Clone());\n"
    "    Console.WriteLine(await t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

const char* kArrayPlainArg =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Worker\n"
    "  public static method Run(a: Array<int>): int\n"
    "    return a[0];\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var a := new Array<int>();\n"
    "    a.Add(7);\n"
    "    using var t := Domain.Spawn(Worker.Run, move a);\n"
    "    Console.WriteLine(await t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

const char* kMutexPlainResult =
    "module M;\n"
    "import System;\n"
    "import System.Threading;\n"
    "public class Worker\n"
    "  public static method Run(n: int): Mutex\n"
    "    return new Mutex();\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var t := Domain.Spawn(Worker.Run, 3);\n"
    "    var z := await t;\n"
    "    Console.WriteLine(1);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

const char* kSharedMutexOwnedArg =
    "module M;\n"
    "import System;\n"
    "import System.Threading;\n"
    "public class Worker\n"
    "  public static method Run(owned s: Shared<Mutex>): int\n"
    "    return 1;\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var m := new Mutex();\n"
    "    using var s := new Shared<Mutex>(move m);\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      using var t := Domain.Spawn(Worker.Run, s.Clone());\n"
    "      total := total + await t;\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The §6.8 diagnostics, BY TEXT.
const char* kArgNotOwned =
    "Domain.Spawn argument is a class type but the entry function does not "
    "take it as `owned`";
const char* kResultNotOwned =
    "Domain.Spawn entry result is a class type but the entry does not return "
    "it as `owned`";

}  // namespace

// R1 — the issue's repro. RED on the base: compiles, the clone leaks.
BEZEL_TEST(spawn_builtin_class_plain_row_10137,
           shared_handle_plain_arg_row_refused_spec_stdlib_6_8) {
    auto r = runAot(kSharedMutexPlainArg);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kArgNotOwned), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// R2 — a built-in collection class on the plain argument row. RED on the
// base: compiles.
BEZEL_TEST(spawn_builtin_class_plain_row_10137,
           array_plain_arg_row_refused_spec_stdlib_6_8) {
    auto r = runAot(kArrayPlainArg);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kArgNotOwned), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// R3 — a built-in class on the plain `R` result row. RED on the base:
// compiles.
BEZEL_TEST(spawn_builtin_class_plain_row_10137,
           mutex_plain_result_row_refused_spec_stdlib_6_8) {
    auto r = runAot(kMutexPlainResult);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kResultNotOwned), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// C1 (BASE-GREEN boundary control) — the `owned` row stays admitted: "clone,
// then move the clone". RED under the wrong fix that refuses a built-in class
// argument whatever the entry parameter's modifier.
BEZEL_TEST(spawn_builtin_class_plain_row_10137,
           shared_handle_owned_arg_row_admitted_control_spec_stdlib_6_8) {
    auto r = runAot(kSharedMutexOwnedArg);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}
