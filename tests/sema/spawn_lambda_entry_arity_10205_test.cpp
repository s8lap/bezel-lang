// fix #10205 (stdlib §6.8 / spec §30.14, v0.361): a `Domain.Spawn` entry
// LAMBDA with a PARAMETER was admitted on the no-parameter row, and the
// lowering called it with the wrong arity — malformed IR.
//
// THE GOVERNING TEXT.
//
//   stdlib §6.8 (v0.361), Bezel_Standard_Library.md:4574-4578 — the Spawn
//   rows, each of which takes the entry's PARAMETERS as SEPARATE arguments:
//       "public static method Spawn(entry: () -> ()): owned Task;
//        public static method Spawn<A>(entry: (owned A) -> (), owned arg: A):
//            owned Task where A: sendable, class;
//        public static method Spawn<A>(entry: (A) -> (), arg: A): owned Task
//            where A: sendable, notnull;"
//   — a ZERO-parameter entry row takes no `arg`, a ONE-parameter entry row
//   takes a matching `arg`. No row binds a parameterised entry without its
//   `arg`.
//
//   spec §30.14 (v0.361), Bezel_Language_Spec.md:10126 — "The compiler
//   enforces at the call site: ... Data enters the new domain only through
//   the explicit `arg` parameters, which must be of sendable types".
//
// THE DEFECT.
//
//   `Domain.Spawn` is a BUILT-IN static surface: stdlib §6.8 declares its
//   `entry` parameter there, and the `Domain` surface carries no
//   `TypeSymbol`, so no DECLARED formal type ever reached the call site and
//   the entry's ARITY was never checked against the number of spawn
//   arguments. A one-argument call whose entry lambda declares a parameter
//   therefore bound the no-parameter row, the entry's parameter was silently
//   dropped, and the lowering emitted a call to the entry lambda's function
//   with ZERO arguments while the lambda's IR takes one.
//
//   MEASURED on the base (0b117b0b8, `bezelc -c`):
//
//       module M;
//       import System;
//       public class C
//         public static async method Main(): Task<int>
//           using var t := Domain.Spawn(lambda(m: int) => 0);
//           var z := await t;
//           Console.WriteLine(z);
//           return 0;
//         end Main;
//       end C;
//
//       Incorrect number of arguments passed to called function!
//         %1 = call i32 %spawn.lam.fn(ptr %spawn.lam.env)
//       bezelc: codegen error: IR verification failed (malformed IR emitted;
//       see report above)
//
//   — the front end ADMITS the call and the program never runs. The same
//   holds for a two-parameter entry lambda.
//
// THE FIX (src/sema/ExprTypecheck_Calls.cpp, the #10137/#10174 Domain.Spawn
// entry/result-row check in `ExprTC::typeCall`).
//
//   The entry lambda's arity must equal the number of spawn arguments: a
//   lambda whose arity matches no row is refused AT THE CALL SITE, with a
//   located diagnostic, before the lowering can emit the malformed call.
//
// ORACLE.
//
//   `runAot` for both rejections (the diagnostic's TEXT at an EXACT
//   line:column of the offending entry lambda).
//
// ROWS.
//   R1 (RED on the base) — the issue's own repro, verbatim: a ONE-parameter
//      entry lambda on a no-argument call.
//   R2 (RED on the base) — the TWO-parameter entry lambda on a no-argument
//      call.
//
//   The ADMITTING twin — a ONE-parameter entry lambda WITH its matching
//   `arg` (stdlib §6.8's `Spawn<A>(entry: (A) -> (), arg: A)` row) — is
//   base-green and is a CONFORMANCE CORPUS case, not a gtest row (a
//   base-green gtest row pins nothing); see the lane's
//   `probes/corpus-candidates/`.
//
// Authority: stdlib §6.8, spec §30.14 (v0.361).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// R1 — the issue's own repro, verbatim.
const char* kIssueRepro =
    "module M;\n"
    "import System;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var t := Domain.Spawn(lambda(m: int) => 0);\n"
    "    var z := await t;\n"
    "    Console.WriteLine(z);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// R2 — the two-parameter entry lambda: stdlib §6.8 declares no row for it
// either (every row binds at most ONE entry parameter, and that row also
// takes the matching `arg`).
const char* kTwoParamRepro =
    "module M;\n"
    "import System;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var t := Domain.Spawn(lambda(m: int, n: int) => 0);\n"
    "    var z := await t;\n"
    "    Console.WriteLine(z);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The call-site diagnostic, BY TEXT.
const char* kEntryArity =
    "Domain.Spawn entry lambda takes";

// The harness writes the program to a temporary file, so the PATH of a
// diagnostic differs per run; the LINE:COL are the program's own and are
// pinned here — the offending entry lambda, not the call.
bool diagnosticAt(const JitResult& r, const char* needle, int line, int col) {
    const std::string want = ":" + std::to_string(line) + ":" +
                             std::to_string(col) + ": " + needle;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(want) != std::string::npos) return true;
    return false;
}

}  // namespace

// R1 — the issue's own repro. RED on the base: it COMPILES, and the compile
// ends in the IR verifier's "IR verification failed (malformed IR emitted)".
BEZEL_TEST(spawn_lambda_entry_arity_10205,
           spawn_lambda_one_param_without_arg_rejected_spec_stdlib_6_8) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kEntryArity), 1);
    BEZEL_EXPECT_TRUE(diagnosticAt(r, kEntryArity, 5, 33));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// R2 — the two-parameter entry lambda. RED on the base: the same
// admission, the same malformed-IR ending.
BEZEL_TEST(spawn_lambda_entry_arity_10205,
           spawn_lambda_two_params_without_arg_rejected_spec_stdlib_6_8) {
    auto r = runAot(kTwoParamRepro);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kEntryArity), 1);
    BEZEL_EXPECT_TRUE(diagnosticAt(r, kEntryArity, 5, 33));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}
