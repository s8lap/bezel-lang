// fix #10174 (stdlib §6.8 / spec §28.3.8 / §28.3 *Producers*, v0.361): a
// `Domain.Spawn` LAMBDA entry that returns a static-storage BORROW was
// admitted on the `() -> owned R` row, and the awaiting domain disposed the
// origin domain's still-live object.
//
// THE GOVERNING TEXT.
//
//   stdlib §6.8 (v0.361), Bezel_Standard_Library.md:4579 — the owned row:
//       "public static method Spawn<R>(entry: () -> owned R): owned OwningTask<R>
//           where R: sendable, class;"
//
//   spec §28.3.8 (v0.361), Bezel_Language_Spec.md:7511 — "A borrowed local may
//   not be returned from a method whose return type is `owned`." and §7517 —
//   "a static-storage-sourced borrow, from a static property getter only,
//   returned through a non-`owned` return type: a bare read of a `static`
//   class- or interface-typed field ... its source being the declaring type's
//   static storage, [K2]'s always-live source".
//
//   spec §28.3 (v0.361) *Producers* — "Static field access `T.f` | Borrowed
//   (source: the type's static storage)".
//
// THE DEFECT.
//
//   `Domain.Spawn` is a BUILT-IN static surface: stdlib §6.8 declares its
//   `entry` parameter there, and the `Domain` surface carries no
//   `TypeSymbol`, so no DECLARED formal type reaches the ownership pass. The
//   §28.3 owned-return check — the one that refuses
//   `var f: () -> owned Msg := lambda() => Holder.M;` ("a borrow cannot be
//   returned as an `owned` value") and `static method Get(): owned Msg return
//   Holder.M;` — reaches a lambda through the TARGET it is checked against,
//   and a Spawn lambda entry had none. The lambda's own inferred type carried
//   no `owned` marker either: sema's lambda-return inference (#4027) sets it
//   only for a FRESH owned class production, which is not the position's row.
//
//   MEASURED on r30-c1 (e6af4f897):
//     `Domain.Spawn(lambda() => Holder.M)`  (`Holder.M: Msg`, a user class)
//         — COMPILES; the run reports
//           "ERROR: AddressSanitizer: heap-use-after-free ... in
//            bz$async$M.C$Main$Resume" (the awaiting domain disposes the
//            static);
//     `Domain.Spawn(lambda() => Holder.M)`  (`Holder.M: Mutex`, a built-in
//         class) — COMPILES (the same admission).
//   The two twins outside Spawn are refused on the same tip with "a borrow
//   cannot be returned as an `owned` value".
//
// THE FIX (src/sema/ExprTypecheck_Calls.cpp, the #10137 Domain.Spawn
// entry/result-row check).
//
//   1. The POSITION's marker: a LAMBDA entry whose result type is a class
//      binds stdlib §6.8's `owned R` row, so the entry's own function type
//      carries `funcReturnOwned` — the flag the ownership pass's
//      `checkOneLambdaOwnedReturnDirectBorrow` reads for an `owned` target.
//      The §28.3 owned-return check therefore reaches the Spawn lambda entry
//      and refuses a borrow with the twins' diagnostic, at the twins'
//      location.
//   2. A `static` member read of a BUILT-IN class is refused at the call
//      site: the ownership pass's borrow classifier gates a field read on
//      `isBorrowableOwnedSinkType`, which admits a USER class always and a
//      BUILT-IN class only for the heads `isBorrowBearingBuiltinClassHead`
//      lists (the plain and owning collections, `StringBuilder`, `Random`,
//      `TextReader`) — `Mutex` (stdlib §6.11) is a heap class that is NOT on
//      that list, so the built-in twin reached the call site unseen.
//
// ORACLE.
//
//   `runAot` for the rejections (the diagnostic's TEXT at an EXACT
//   line:column of the offending return expression), `runAotChecked` for the
//   controls (the ASan/LSan leg: the program compiles, runs 200x, exits 0,
//   prints its count and leaks nothing).
//
// ROWS.
//   R1 (RED on the base) — the issue's own repro: a USER class static field
//      read through the `owned R` row.
//   R2 (RED on the base) — the BUILT-IN class twin (`Holder.M: Mutex`).
//   C1 (BASE-GREEN boundary control) — the fresh twin `lambda() => new Msg()`:
//      still admitted, 200x, no leak. RED under the wrong fix that refuses
//      every class-result lambda entry.
//   C2 (BASE-GREEN boundary control) — the twin that returns a LOCAL the
//      lambda itself created (`lambda() => do var m := new Msg(); return m;
//      end`): still admitted, 200x, no leak. RED under the wrong fix that
//      demands a FRESH production (the §28.3 rule admits an owned local the
//      entry owns).
//
// Authority: stdlib §6.8, spec §28.3, §28.3.8, §30.14 (v0.361).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// R1 — the issue's own repro, verbatim (`l_static_borrow_user2.bzl`).
const char* kIssueRepro =
    "module M;\n"
    "import System;\n"
    "public sealed class Msg\n"
    "  public N: int;\n"
    "  public constructor()\n"
    "    N := 4;\n"
    "  end constructor;\n"
    "end Msg;\n"
    "public class Holder\n"
    "  public static readonly M: Msg := new Msg();\n"
    "end Holder;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    for var i in 0..<50 do\n"
    "      using var t := Domain.Spawn(lambda() => Holder.M);\n"
    "      var z := await t;\n"
    "    end for;\n"
    "    Console.WriteLine(Holder.M.N);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// R2 — the BUILT-IN class twin of the same admission (`Holder.M: Mutex`).
const char* kMutexTwin =
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public static readonly M: Mutex := new Mutex();\n"
    "end Holder;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    for var i in 0..<50 do\n"
    "      using var t := Domain.Spawn(lambda() => Holder.M);\n"
    "      var z := await t;\n"
    "    end for;\n"
    "    Console.WriteLine(\"done\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// C1 — the fresh twin: a `new Msg()` IS an owned value on the `owned R` row.
const char* kFreshTwin =
    "module M;\n"
    "import System;\n"
    "public sealed class Msg\n"
    "  public N: int;\n"
    "  public constructor()\n"
    "    N := 4;\n"
    "  end constructor;\n"
    "end Msg;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      using var t := Domain.Spawn(lambda() => new Msg());\n"
    "      var z := await t;\n"
    "      total := total + z.N;\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// C2 — the twin that returns a LOCAL the entry itself created: §28.3's
// borrow-lifetime rule refuses a BORROW, and this local is the entry's own
// value (a transfer), so the row stays admitted.
const char* kLocalCreatedTwin =
    "module M;\n"
    "import System;\n"
    "public sealed class Msg\n"
    "  public N: int;\n"
    "  public constructor()\n"
    "    N := 4;\n"
    "  end constructor;\n"
    "end Msg;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      using var t := Domain.Spawn(lambda() => do var m := new Msg(); return m; end);\n"
    "      var z := await t;\n"
    "      total := total + z.N;\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The §28.3 owned-return diagnostic, BY TEXT (the twins' own wording — the
// Spawn lambda entry must be refused the way the two twins outside Spawn
// are).
const char* kBorrowCannotBeReturned =
    "a borrow cannot be returned as an `owned` value: the lambda is checked "
    "against a target function type whose return is `owned`";

// The call-site diagnostic for the BUILT-IN class twin: §28.3's producers
// table row "Static field access `T.f` | Borrowed (source: the type's static
// storage)" and §28.3.8 clause 2.
const char* kStaticMemberBorrow =
    "a `static` member read is a borrow of the origin domain's always-live "
    "storage and may not cross the domain boundary as the `owned R` row's "
    "result";

// The harness writes the program to a temporary file, so the PATH of a
// diagnostic differs per run; the LINE:COL are the program's own and are
// pinned here — the offending return expression, not the call.
bool diagnosticAt(const JitResult& r, const char* needle, int line, int col) {
    const std::string want = ":" + std::to_string(line) + ":" +
                             std::to_string(col) + ": " + needle;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(want) != std::string::npos) return true;
    return false;
}

// The control oracle: the program compiles, links, runs 200x, exits 0,
// prints `expectedStdout` and leaks nothing (the ASan/LSan leg).
void expectRunsClean(const std::string& program,
                     const std::string& expectedStdout) {
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "AddressSanitizer"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "LeakSanitizer"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedStdout);
}

}  // namespace

// R1 — the issue's own repro. RED on the base: it COMPILES, and the run
// reports a heap-use-after-free (the awaiting domain disposes the static).
BEZEL_TEST(spawn_lambda_entry_owned_return_10174,
           spawn_lambda_static_borrow_entry_refused_spec_28_3_8) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kBorrowCannotBeReturned), 1);
    BEZEL_EXPECT_TRUE(diagnosticAt(r, kBorrowCannotBeReturned, 15, 47));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// R2 — the BUILT-IN class twin. RED on the base: it COMPILES (the same
// admission, with no crash to show for it).
BEZEL_TEST(spawn_lambda_entry_owned_return_10174,
           spawn_lambda_static_mutex_borrow_entry_refused_spec_stdlib_6_8) {
    auto r = runAot(kMutexTwin);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kStaticMemberBorrow), 1);
    BEZEL_EXPECT_TRUE(diagnosticAt(r, kStaticMemberBorrow, 9, 47));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// C1 (BASE-GREEN boundary control) — the fresh twin stays admitted and runs
// clean. RED under the wrong fix that refuses every class-result lambda
// entry.
BEZEL_TEST(spawn_lambda_entry_owned_return_10174,
           spawn_lambda_fresh_entry_admitted_control_spec_stdlib_6_8) {
    expectRunsClean(kFreshTwin, std::string("800\n"));
}

// C2 (BASE-GREEN boundary control) — the twin that returns a local the entry
// itself created stays admitted and runs clean. RED under the wrong fix that
// demands a FRESH production.
BEZEL_TEST(spawn_lambda_entry_owned_return_10174,
           spawn_lambda_local_created_entry_admitted_control_spec_28_3_8) {
    expectRunsClean(kLocalCreatedTwin, std::string("800\n"));
}
